// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "grafite/dsp/oversampled_ladder.hpp"
#include "grafite/dsp/nonlinear_ladder.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <iostream>
#include <limits>
#include <numbers>
#include <vector>

using namespace grafite;
using namespace grafite::dsp;
using event::Event;
using event::ParameterEvent;
constexpr auto cutoff_id = OversampledLadderNode::cutoff_id;
constexpr auto resonance_id = OversampledLadderNode::resonance_id;
constexpr auto drive_id = OversampledLadderNode::drive_id;
constexpr double pi = std::numbers::pi_v<double>;

namespace {

struct Frame {
    Sample x = 0, right = 0, hz = 0, k = 0, octave = 0;
};

using Stereo = std::array<Sample, 2>;

// Independent direct process harness, with mutable output views.
struct Harness {
    AudioBuffer audio, cutoff, resonance, octaves, output;
    std::array<ConstAudioBufferView, 4> inputs;
    std::array<AudioBufferView, 1> outputs;

    explicit Harness(FrameCount block, ChannelCount channels = 2)
        : audio(channels, block), cutoff(1, block), resonance(1, block),
          octaves(1, block), output(channels, block),
          inputs{audio.view(), cutoff.view(), resonance.view(), octaves.view()},
          outputs{output.view()}
    {}

    void set(FrameCount i, const Frame& frame)
    {
        audio.view()(0, i) = frame.x;
        if (audio.view().channels() == 2) audio.view()(1, i) = frame.right;
        cutoff.view()(0, i) = frame.hz;
        resonance.view()(0, i) = frame.k;
        octaves.view()(0, i) = frame.octave;
    }

    template<class NodeType>
    void process(NodeType& node, FrameCount n, FrameIndex start,
                 const std::vector<Event>& events = {})
    {
        const std::array<event::ConstEventBufferView, 1> event_views{{
            {events.data(), events.size()}
        }};
        node.process(ProcessContext(n, start, inputs, outputs, event_views, {}));
    }
};

template<class NodeType>
std::vector<Stereo> render(NodeType& node, FrameCount block,
                           const std::vector<Frame>& frames,
                           const std::vector<Event>& changes = {})
{
    Harness h(block);
    std::vector<Stereo> result;
    result.reserve(frames.size());
    for (FrameCount start = 0; start < frames.size();) {
        const auto n = std::min<FrameCount>(block, frames.size() - start);
        std::vector<Event> local;
        for (const auto& event : changes)
            if (event.frame_offset() >= start && event.frame_offset() < start + n)
                local.push_back(event.with_frame_offset(event.frame_offset() - start));
        for (FrameCount i = 0; i < n; ++i) h.set(i, frames[start + i]);
        h.process(node, 0, start, local);
        h.process(node, n, start, local);
        for (FrameCount i = 0; i < n; ++i) {
            const Stereo y{h.output.view()(0, i), h.output.view()(1, i)};
            GRAFITE_CHECK(std::isfinite(y[0]) && std::isfinite(y[1]));
            result.push_back(y);
        }
        start += n;
    }
    return result;
}

using Fir = grafite::dsp::detail::FixedOversamplingFir;

// Independent direct-form reference coefficients. Express Blackman
// as 0.34 - 0.5*cos(a) + 0.16*cos(a)^2 instead of cos(2*a).
std::vector<long double> reference_taps(unsigned factor)
{
    const unsigned half = 32 * factor, length = 2 * half + 1;
    constexpr long double p = std::numbers::pi_v<long double>;
    const long double fc = 0.44L / factor;
    std::vector<long double> h(length);
    long double sum = 0;
    for (unsigned j = 0; j < length; ++j) {
        const long double n = static_cast<long double>(j) - half;
        const long double c = std::cos(p * j / half);
        const long double w = (j == 0 || j + 1 == length) ? 0 :
            0.34L - 0.5L * c + 0.16L * c * c;
        h[j] = w * (n == 0 ? 2 * fc :
            std::sin(2 * p * fc * n) / (p * n));
        sum += h[j];
    }
    for (auto& v : h) v /= sum;
    return h;
}

std::complex<double> spectrum(const std::vector<double>& x,
                              double rate, double hz,
                              std::size_t start, double scale)
{
    std::complex<double> result{};
    for (std::size_t n = start; n < x.size(); ++n) {
        const double a = 2 * pi * hz * n / rate;
        result += x[n] * std::complex<double>(std::cos(a), -std::sin(a));
    }
    return result * scale;
}

double tone(const std::vector<double>& x, double rate, double hz)
{
    return std::abs(spectrum(x, rate, hz, x.size() / 2,
                             2.0 / (x.size() - x.size() / 2)));
}

std::complex<double> complex_tone(const std::vector<Stereo>& x,
                                  double rate, double hz)
{
    std::vector<double> mono;
    mono.reserve(x.size());
    for (const auto& y : x) mono.push_back(y[0]);
    return spectrum(mono, rate, hz, mono.size() / 2,
                    2.0 / (mono.size() - mono.size() / 2));
}

void test_fir()
{
    for (unsigned factor : {2U, 4U}) {
        const Fir fir(factor);
        Fir::Channel state{};
        std::vector<double> impulse(160);
        const auto taps = reference_taps(factor);
        for (unsigned n = 0; n < impulse.size(); ++n) {
            fir.push_input(state, n == 0 ? 1 : 0);
            for (unsigned p = 0; p < factor; ++p) {
                fir.push_output(state, fir.interpolate(state, p));
                if (p == 0) impulse[n] = fir.decimate(state);
            }
            // Direct convolution of the interpolation/decimation FIRs.
            const auto m = n * factor;
            long double ref = 0;
            for (unsigned j = 0; j < taps.size() && j <= m; ++j)
                if (m - j < taps.size())
                    ref += factor * taps[j] * taps[m - j];
            GRAFITE_CHECK_NEAR(impulse[n], ref, 1e-12);
        }
        const auto peak = std::max_element(impulse.begin(), impulse.end());
        GRAFITE_CHECK(peak - impulse.begin() == Fir::latency_frames);
        for (unsigned n = 0; n <= 128; ++n)
            GRAFITE_CHECK_NEAR(impulse[n], impulse[128 - n], 1e-12);
        const double dc = spectrum(impulse, 48000, 0, 0, 1).real();
        const double pass = std::abs(spectrum(impulse, 48000, 18000, 0, 1));
        const double nyquist = std::abs(spectrum(impulse, 48000, 24000, 0, 1));
        GRAFITE_CHECK_NEAR(dc, 1, 1e-5);
        GRAFITE_CHECK_NEAR(pass, 1, 0.005);
        GRAFITE_CHECK(nyquist < 1e-5);

        // Independently measure interpolation image and decimation alias
        // rejection rather than relying on a higher native sample rate.
        state = {};
        std::vector<double> up, down;
        constexpr unsigned count = 4800;
        up.reserve(count * factor);
        down.reserve(count);
        for (unsigned n = 0; n < count; ++n) {
            fir.push_input(state, std::cos(2 * pi * 9000 * n / 48000));
            for (unsigned p = 0; p < factor; ++p) {
                up.push_back(fir.interpolate(state, p));
                const double high = std::cos(2 * pi * 27000 *
                    (n * factor + p) / (48000 * factor));
                fir.push_output(state, high);
                if (p == 0) down.push_back(fir.decimate(state));
            }
        }
        const double fundamental = tone(up, 48000 * factor, 9000);
        const double image = tone(up, 48000 * factor, 39000) / fundamental;
        const double alias = tone(down, 48000, 21000);
        GRAFITE_CHECK_NEAR(fundamental, 1, 0.001);
        GRAFITE_CHECK(image < 2e-4 && alias < 2e-4);
        std::cout << "oversampling_fir_factor=" << factor
                  << " delay_frames=" << Fir::latency_frames
                  << " pass_18khz_db=" << 20 * std::log10(pass)
                  << " image_39khz_dbc=" << 20 * std::log10(image)
                  << " decimation_alias_21khz_db=" << 20 * std::log10(alias)
                  << '\n';
    }
}

// Compare streaming FIR + delayed controls against an offline
// high-rate nonlinear node and two independently evaluated convolutions.
// Moderate, exactly representable CVs isolate timing from float rounding.
void test_reference()
{
    for (unsigned factor : {2U, 4U}) {
        for (double rate : {8000.0, 48000.0}) {
            constexpr FrameCount count = 384;
            std::vector<Frame> x(count);
            for (FrameCount n = 0; n < count; ++n) {
                x[n].x = static_cast<Sample>(0.25 *
                    std::cos(2 * pi * 440 * n / rate));
                x[n].hz = n % 17 < 8 ? 3000.0F : -500.0F;
                x[n].octave = n % 23 < 12 ? 1.0F : -1.0F;
                x[n].k = n % 31 < 15 ? 0.5F : -1.0F;
            }
            const std::vector<Event> changes{
                ParameterEvent::make(60, drive_id, 4),
                ParameterEvent::make_initial(120, drive_id, 0.5)
            };
            const auto h = reference_taps(factor);
            std::vector<Frame> high(count * factor);
            for (FrameCount m = 0; m < high.size(); ++m) {
                long double u = 0;
                for (std::size_t j = m % factor; j < h.size() && j <= m;
                     j += factor)
                    u += factor * h[j] * x[(m - j) / factor].x;
                high[m].x = static_cast<Sample>(u);
                const auto n = m / factor;
                if (n >= Fir::input_delay_frames) {
                    const auto& cv = x[n - Fir::input_delay_frames];
                    const double hz = std::clamp(
                        (1000.0 + cv.hz) * std::exp2(cv.octave),
                        5.0, std::min(20000.0, 0.45 * rate));
                    high[m].hz = static_cast<Sample>(hz - 1000);
                    high[m].k = cv.k;
                }
            }
            std::vector<Event> high_changes;
            for (const auto& e : changes)
                high_changes.push_back(e.with_frame_offset(
                    (e.frame_offset() + Fir::input_delay_frames) * factor));
            NonlinearLadderNode reference(2, {1000, 2, 1});
            reference.prepare({rate * factor, 64, 16});
            const auto y_high = render(reference, 64, high, high_changes);
            OversampledLadderNode os(2, {1000, 2, 1}, 0, factor);
            os.prepare({rate, 64, 16});
            const auto y = render(os, 64, x, changes);
            double maximum_error = 0;
            for (FrameCount n = 0; n < count; ++n) {
                const auto m = n * factor;
                long double v = 0;
                for (std::size_t j = 0; j < h.size() && j <= m; ++j)
                    v += h[j] * y_high[m - j][0];
                const double error = std::abs(y[n][0] - static_cast<double>(v));
                GRAFITE_CHECK(error < 3e-7 && y[n][1] == 0);
                maximum_error = std::max(maximum_error, error);
            }
            for (FrameCount block : {7, 1}) {
                os.reset();
                GRAFITE_CHECK(render(os, block, x, changes) == y);
            }
            std::cout << "oversampled_reference_factor=" << factor
                      << " host_rate=" << rate
                      << " max_error=" << maximum_error << '\n';
        }
    }
}

std::vector<Frame> sine_input(double rate, double hz, double amplitude,
                              FrameCount count)
{
    std::vector<Frame> x(count);
    for (FrameCount i = 0; i < count; ++i)
        x[i].x = static_cast<Sample>(
            amplitude * std::cos(2 * pi * hz * i / rate));
    return x;
}

void test_response_and_alias()
{
    constexpr double rate = 48000;
    const auto x = sine_input(rate, 9000, 0.8, 24000);
    NonlinearLadderNode native(2, {18000, 0, 4});
    native.prepare({rate, 64, 16});
    const auto native_y = render(native, 64, x);
    const double native_ratio = std::abs(complex_tone(native_y, rate, 3000)) /
        std::abs(complex_tone(native_y, rate, 9000));
    GRAFITE_CHECK(native_ratio > 0.05 && native_ratio < 0.15);
    double previous = native_ratio;
    for (unsigned factor : {2U, 4U}) {
        OversampledLadderNode node(2, {18000, 0, 4}, 0, factor);
        node.prepare({rate, 64, 16});
        const auto y = render(node, 64, x);
        const double fundamental = std::abs(complex_tone(y, rate, 9000));
        const double ratio = std::abs(complex_tone(y, rate, 3000)) / fundamental;
        GRAFITE_CHECK(fundamental > 0.6 && fundamental < 0.9);
        GRAFITE_CHECK(ratio > 0 && ratio < previous * 0.25);
        const double db = 20 * std::log10(ratio);
        GRAFITE_CHECK(db < (factor == 2 ? -35 : -60));
        previous = ratio;
        std::cout << "oversampled_alias_factor=" << factor
                  << " folded_3khz_dbc=" << db
                  << " reduction_db=" << 20 * std::log10(native_ratio / ratio)
                  << " fundamental=" << fundamental << '\n';

        // Small-signal pole gain and phase including both FIR delays.
        // Cutoff prewarping uses the internal rate, so use the pole
        // frequency, where the ladder gain is exactly -1/(4-k).
        constexpr double amplitude = 1e-5, k = 2, cutoff = 1000;
        OversampledLadderNode small(2, {cutoff, k, 1}, 0, factor);
        small.prepare({rate, 64, 16});
        const auto sy = render(small, 64,
            sine_input(rate, cutoff, amplitude, 24000));
        const auto response = complex_tone(sy, rate, cutoff) / amplitude;
        const double phase = -2 * pi * cutoff * Fir::latency_frames / rate;
        const auto expected = -std::complex<double>(
            std::cos(phase), std::sin(phase)) / (4 - k);
        GRAFITE_CHECK_NEAR(std::abs(response - expected), 0, 2e-4);
        std::cout << "oversampled_small_signal_factor=" << factor
                  << " gain=" << std::abs(response)
                  << " complex_error=" << std::abs(response - expected) << '\n';
    }
}

double tail_rms(const std::vector<Stereo>& y, std::size_t count)
{
    double sum = 0;
    for (std::size_t i = y.size() - count; i < y.size(); ++i)
        sum += static_cast<double>(y[i][0]) * y[i][0];
    return std::sqrt(sum / count);
}

void test_oscillation()
{
    for (unsigned factor : {2U, 4U}) {
        std::vector<Frame> x(48000);
        x[0].x = 0.01F;
        for (double k : {3.8, 4.5, 6.0}) {
            OversampledLadderNode node(2, {1000, k, 1}, 0, factor);
            node.prepare({48000, 64, 16});
            const auto rest = render(node, 7, std::vector<Frame>(256));
            for (const auto& f : rest) GRAFITE_CHECK(f[0] == 0 && f[1] == 0);
            const auto y = render(node, 64, x);
            const double rms = tail_rms(y, 12000);
            if (k < 4) {
                GRAFITE_CHECK(rms < 1e-8);
            } else {
                double first = 0, last = 0;
                unsigned crossings = 0;
                for (std::size_t i = 36001; i < y.size(); ++i) {
                    const double a = y[i - 1][0], b = y[i][0];
                    if (a <= 0 && b > 0) {
                        last = i - 1 - a / (b - a);
                        if (!crossings++) first = last;
                    }
                }
                GRAFITE_CHECK(crossings > 100 && rms > 0.07 && rms < 0.19);
                const double hz = 48000 * (crossings - 1) / (last - first);
                GRAFITE_CHECK_NEAR(hz, 1000, 3);
                std::cout << "oversampled_oscillation_factor=" << factor
                          << " resonance=" << k << " hz=" << hz
                          << " rms=" << rms << '\n';
            }
            node.reset();
            const auto after = render(node, 7, std::vector<Frame>(256));
            for (const auto& f : after) GRAFITE_CHECK(f[0] == 0 && f[1] == 0);
        }
    }
}

void test_events_and_stress()
{
    const auto nan = std::numeric_limits<Sample>::quiet_NaN();
    const auto inf = std::numeric_limits<Sample>::infinity();
    const auto max = std::numeric_limits<Sample>::max();
    const std::vector<Event> changes{
        ParameterEvent::make(2, cutoff_id, 2000),
        ParameterEvent::make(2, resonance_id, 2.5),
        ParameterEvent::make(2, drive_id, 3),
        ParameterEvent::make(3, cutoff_id, 0),
        ParameterEvent::make(3, resonance_id, 7),
        ParameterEvent::make(3, drive_id, 0),
        ParameterEvent::make(4, cutoff_id, 1000),
        ParameterEvent::make(4, resonance_id, 0.5),
        ParameterEvent::make(4, drive_id, 1),
        ParameterEvent::make(5, drive_id, 8),
        ParameterEvent::make(5, drive_id, 1),
        ParameterEvent::make_initial(8, cutoff_id, 2000),
        ParameterEvent::make_initial(8, resonance_id, 2.5),
        ParameterEvent::make_initial(8, drive_id, 3),
        ParameterEvent::make(10, cutoff_id, 1500),
        ParameterEvent::make(10, resonance_id, 1.5),
        ParameterEvent::make(10, drive_id, 2),
        ParameterEvent::make(12, cutoff_id, 1500),
        ParameterEvent::make(12, resonance_id, 1.5),
        ParameterEvent::make(12, drive_id, 2),
        ParameterEvent::make(14, cutoff_id, 20001)
    };
    const std::array<double, 16> hz{1000, 1000, 1250, 1500, 1375,
        1250, 1125, 1000, 2000, 2000, 1875, 1750, 1625, 1500, 1500, 1500};
    const std::array<double, 16> k{0.5, 0.5, 1, 1.5, 1.25, 1, 0.75, 0.5,
        2.5, 2.5, 2.25, 2, 1.75, 1.5, 1.5, 1.5};
    const std::array<double, 16> drive{1, 1, 1.5, 2, 1.75, 1.5, 1.25, 1,
        3, 3, 2.75, 2.5, 2.25, 2, 2, 2};
    std::vector<Event> explicit_targets;
    for (FrameCount n = 0; n < 16; ++n) {
        explicit_targets.push_back(ParameterEvent::make_initial(n, cutoff_id, hz[n]));
        explicit_targets.push_back(ParameterEvent::make_initial(n, resonance_id, k[n]));
        explicit_targets.push_back(ParameterEvent::make_initial(n, drive_id, drive[n]));
    }
    const auto input = sine_input(48000, 440, 0.5, 384);
    for (unsigned factor : {2U, 4U}) {
        OversampledLadderNode node(2, {1000, 0.5, 1}, 4.0 / 48000, factor);
        OversampledLadderNode direct(2, {1000, 0.5, 1}, 0, factor);
        node.prepare({48000, 64, 64});
        direct.prepare({48000, 64, 64});
        const auto expected = render(direct, 7, input, explicit_targets);
        for (FrameCount block : {64, 7, 1}) {
            node.reset();
            GRAFITE_CHECK(render(node, block, input, changes) == expected);
            GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, drive_id) == 2);
        }
        node.reset();
        direct.reset();
        const auto neutral = render(direct, 64, input);
        // Audio and controls have independent timing: a changed scalar
        // cannot affect any internal sample before its 32-frame delay.
        const auto changed = render(node, 64, input, changes);
        for (unsigned n = 0; n < 34; ++n)
            GRAFITE_CHECK(neutral[n] == changed[n]);
        GRAFITE_CHECK(neutral != changed);
        node.reset();
        GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, drive_id) == 1);

        // Extreme finite input and arbitrary CV, including nonfinite
        // modulation. At internal cutoff/rate <=0.225, stages are
        // convex; the output FIR's absolute tap sum is below 3.
        const std::array<Frame, 8> cases{{
            {max, 0, 0, 0, 0}, {-max, 0, max, max, 16},
            {4, 0, -1500, -100, -16}, {-4, 0, 10000, 6, 100},
            {1, 0, nan, nan, inf}, {-1, 0, inf, inf, nan},
            {0.5F, 0, 1000, 0, -1}, {-0.5F, 0, -500, 1, 2}
        }};
        std::vector<Frame> x(2048);
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] = cases[(i + i / 17) % cases.size()];
        for (double rate : {8000.0, 44100.0, 48000.0, 96000.0}) {
            OversampledLadderNode stress(2, {1000, 3, 8}, 0, factor);
            stress.prepare({rate, 64, 16});
            const auto y = render(stress, 64, x);
            for (const auto& f : y) {
                GRAFITE_CHECK(std::abs(f[0]) < 3 && f[1] == 0);
            }
            auto clean = x;
            for (auto& f : clean) {
                if (!std::isfinite(f.hz)) f.hz = 0;
                if (!std::isfinite(f.k)) f.k = 0;
                if (!std::isfinite(f.octave)) f.octave = 0;
            }
            stress.reset();
            GRAFITE_CHECK(render(stress, 7, clean) == y);
            for (std::size_t i = 0; i < 80; ++i) clean[i].right = 0.5F;
            clean[80].right = nan;
            clean[120].right = inf;
            stress.reset();
            const auto isolated = render(stress, 1, clean);
            GRAFITE_CHECK(isolated[79][1] != 0);
            for (std::size_t i = 0; i < isolated.size(); ++i) {
                GRAFITE_CHECK(isolated[i][0] == y[i][0]);
                if (i >= 80) GRAFITE_CHECK(isolated[i][1] == 0);
            }
        }
    }
}

double benchmark(unsigned factor, bool varying)
{
    constexpr FrameCount block = 512;
    constexpr unsigned repetitions = 400;
    OversampledLadderNode node(1, {1000, 3, 2}, 0, factor);
    node.prepare({48000, block, 16});
    Harness h(block, 1);
    for (FrameCount i = 0; i < block; ++i) {
        const auto x = static_cast<Sample>(std::sin(2 * pi * i / block));
        h.set(i, {x, 0, 0, varying ? x : 0, varying ? x : 0});
    }
    for (unsigned i = 0; i < 10; ++i) h.process(node, block, 0);
    const auto start = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < repetitions; ++i) h.process(node, block, 0);
    const auto stop = std::chrono::steady_clock::now();
    GRAFITE_CHECK(std::isfinite(h.output.view()(0, block - 1)));
    return std::chrono::duration<double, std::nano>(stop - start).count() /
        (repetitions * static_cast<double>(block));
}

} // namespace

int main()
{
    test_fir();
    test_reference();
    test_response_and_alias();
    test_oscillation();
    test_events_and_stress();
    for (unsigned factor : {2U, 4U}) {
        const double fixed = benchmark(factor, false);
        const double active = benchmark(factor, true);
        std::cout << "oversampled_ladder_factor=" << factor
                  << " fixed_ns_per_host_sample=" << fixed
                  << " active_ns_per_host_sample=" << active << '\n';
    }
}
