// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "grafite/dsp/linear_ladder.hpp"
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
constexpr auto cutoff_id = NonlinearLadderNode::cutoff_id;
constexpr auto resonance_id = NonlinearLadderNode::resonance_id;
constexpr auto drive_id = NonlinearLadderNode::drive_id;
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

// Independent extended-precision bisection oracle, with no Newton
// step and no reuse of the production saturation/derivative helpers.
long double reference_root(long double p, long double a)
{
    long double lo = -1, hi = 1;
    for (unsigned i = 0; i < 80; ++i) {
        const long double u = (lo + hi) / 2;
        const long double z = p - a * u;
        if (u < z / std::hypot(1.0L, z)) lo = u;
        else hi = u;
    }
    return (lo + hi) / 2;
}

void test_solver()
{
    using grafite::dsp::detail::solve_nonlinear_ladder_input;
    double max_error = 0, max_residual = 0;
    for (double a : {0.0, 1e-12, 0.01, 0.25, 1.0, 3.0, 6.0}) {
        for (int n = -600; n <= 600; ++n) {
            const double p = n / 50.0;
            const double u = solve_nonlinear_ladder_input(p, a);
            const long double expected = reference_root(p, a);
            const long double z = static_cast<long double>(p) - a * u;
            const double error = std::abs(u - static_cast<double>(expected));
            const double residual = std::abs(
                u - static_cast<double>(z / std::hypot(1.0L, z)));
            GRAFITE_CHECK(std::isfinite(u) && std::abs(u) <= 1);
            GRAFITE_CHECK(error <= 3e-12 && residual <= 1e-11);
            GRAFITE_CHECK_NEAR(u, -solve_nonlinear_ladder_input(-p, a), 1e-12);
            max_error = std::max(max_error, error);
            max_residual = std::max(max_residual, residual);
        }
        for (double p : {1e-15, 1e-9, 1e6, 1e20, 1e40}) {
            const double u = solve_nonlinear_ladder_input(p, a);
            GRAFITE_CHECK_NEAR(u, reference_root(p, a), 3e-12);
            GRAFITE_CHECK_NEAR(u, -solve_nonlinear_ladder_input(-p, a), 1e-12);
        }
        GRAFITE_CHECK(solve_nonlinear_ladder_input(0, a) == 0);
    }
    std::cout << "nonlinear_ladder_solver_max_error=" << max_error
              << " max_residual=" << max_residual << '\n';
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

// Coherent complex amplitude over the second half of a render.
std::complex<double> tone(const std::vector<Stereo>& y,
                          double rate, double hz)
{
    std::complex<double> sum{};
    const auto start = y.size() / 2;
    for (std::size_t i = start; i < y.size(); ++i) {
        const double phase = 2 * pi * hz * i / rate;
        sum += static_cast<double>(y[i][0]) *
            std::complex<double>(std::cos(phase), -std::sin(phase));
    }
    return sum * (2.0 / (y.size() - start));
}

std::vector<Stereo> sine_render(double rate, NonlinearLadderSpec spec,
                               double hz, double amplitude)
{
    NonlinearLadderNode node(2, spec);
    node.prepare({rate, 64, 16});
    return render(node, 64,
                  sine_input(rate, hz, amplitude,
                             static_cast<FrameCount>(rate / 2)));
}

void test_small_signal()
{
    constexpr double amplitude = 1e-5, drive = 2;
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        for (double k : {0.0, 2.0, 3.8}) {
            auto x = sine_input(rate, 1000, amplitude,
                                static_cast<FrameCount>(rate / 2));
            NonlinearLadderNode nonlinear(2, {1000, k, drive});
            LinearLadderNode linear(2, {1000, k});
            nonlinear.prepare({rate, 64, 16});
            linear.prepare({rate, 64, 16});
            const auto y = render(nonlinear, 64, x);
            for (auto& f : x) f.x *= static_cast<Sample>(drive);
            const auto ref = render(linear, 64, x);
            const auto h = tone(y, rate, 1000) / (amplitude * drive);
            const auto h0 = tone(ref, rate, 1000) / (amplitude * drive);
            GRAFITE_CHECK_NEAR(std::abs(h - h0), 0, 2e-5);
            GRAFITE_CHECK_NEAR(std::abs(h0 - std::complex<double>{
                -1 / (4 - k), 0}), 0, 2e-5);
            for (const auto& frame : y) GRAFITE_CHECK(frame[1] == 0);
            if (rate == 48000)
                std::cout << "nonlinear_small_signal_resonance=" << k
                          << " gain=" << std::abs(h)
                          << " linear_error=" << std::abs(h - h0) << '\n';
        }
    }
}

double tail_rms(const std::vector<Stereo>& y, std::size_t count)
{
    GRAFITE_CHECK(count && count <= y.size());
    double sum = 0;
    for (std::size_t i = y.size() - count; i < y.size(); ++i)
        sum += static_cast<double>(y[i][0]) * y[i][0];
    return std::sqrt(sum / count);
}

double tail_frequency(const std::vector<Stereo>& y, double rate,
                      std::size_t count)
{
    std::vector<double> crossings;
    for (std::size_t i = y.size() - count + 1; i < y.size(); ++i) {
        const double a = y[i - 1][0], b = y[i][0];
        if (a <= 0 && b > 0) crossings.push_back(i - 1 - a / (b - a));
    }
    GRAFITE_CHECK(crossings.size() >= 10);
    return rate * (crossings.size() - 1) /
        (crossings.back() - crossings.front());
}

void test_oscillation()
{
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        const auto count = static_cast<FrameCount>(rate);
        const auto tail = count / 4;
        std::vector<Frame> x(count);
        for (double k : {3.8, 4.5, 6.0}) {
            NonlinearLadderNode node(2, {1000, k, 1});
            node.prepare({rate, 64, 16});
            // Exact rest is an invariant, even above threshold.
            const auto silence = render(node, 64, std::vector<Frame>(256));
            for (const auto& f : silence) GRAFITE_CHECK(f[0] == 0 && f[1] == 0);
            x[0].x = 0.01F;
            const auto y = render(node, 64, x);
            for (const auto& f : y) GRAFITE_CHECK(f[1] == 0);
            const double rms = tail_rms(y, tail);
            if (k < 4) {
                GRAFITE_CHECK(rms < 1e-8);
            } else {
                const double hz = tail_frequency(y, rate, tail);
                GRAFITE_CHECK_NEAR(hz, 1000, 3);
                GRAFITE_CHECK(rms > 0.07 && rms < 0.19);
                // Limit-cycle amplitude remains steady after settling.
                const auto mid = std::vector<Stereo>(y.begin(),
                    y.end() - static_cast<std::ptrdiff_t>(tail));
                GRAFITE_CHECK_NEAR(tail_rms(mid, tail), rms, 0.002);
                std::cout << "nonlinear_self_oscillation_rate=" << rate
                          << " resonance=" << k << " hz=" << hz
                          << " rms=" << rms << '\n';
            }
            node.reset();
            const auto after = render(node, 7, std::vector<Frame>(256));
            for (const auto& f : after) GRAFITE_CHECK(f[0] == 0 && f[1] == 0);
        }
    }
}

void test_harmonics_and_aliasing()
{
    // At fixed low frequency, increasing signal amplitude engages the
    // saturator rather than a linear gain stage or an output clipper.
    const auto quiet = sine_render(48000, {3000, 1, 4}, 440, 0.0001);
    const auto loud = sine_render(48000, {3000, 1, 4}, 440, 0.5);
    const double q1 = std::abs(tone(quiet, 48000, 440));
    const double l1 = std::abs(tone(loud, 48000, 440));
    const double q3 = std::abs(tone(quiet, 48000, 1320)) / q1;
    const double l3 = std::abs(tone(loud, 48000, 1320)) / l1;
    const double l2 = std::abs(tone(loud, 48000, 880)) / l1;
    GRAFITE_CHECK(q3 < 1e-5 && l3 > 0.05 && l3 < 0.15 && l2 < 1e-5);
    GRAFITE_CHECK(l1 / 0.5 < q1 / 0.0001);
    std::cout << "nonlinear_third_harmonic_quiet=" << q3
              << " loud=" << l3 << " loud_second=" << l2 << '\n';

    // 5*9000 folds to 3000 Hz at 48 kHz. At higher native rates
    // that harmonic no longer folds there; higher orders still may.
    // This is an alias diagnostic, not an oversampling implementation
    // or a universal alias-free claim.
    double previous = 1;
    for (double rate : {48000.0, 96000.0, 192000.0}) {
        const auto y = sine_render(rate, {18000, 0, 4}, 9000, 0.8);
        const double fundamental = std::abs(tone(y, rate, 9000));
        const double folded = std::abs(tone(y, rate, 3000));
        const double ratio = folded / fundamental;
        GRAFITE_CHECK(fundamental > 0.1 && ratio > 0);
        GRAFITE_CHECK(ratio < previous * 0.25);
        if (rate == 48000) GRAFITE_CHECK(ratio > 0.05 && ratio < 0.15);
        if (rate == 192000) GRAFITE_CHECK(ratio < 0.002);
        previous = ratio;
        std::cout << "nonlinear_alias_rate=" << rate
                  << " folded_3khz_dbc=" << 20 * std::log10(ratio) << '\n';
    }
}

void test_events()
{
    NonlinearLadderNode node(2, {1000, 0.5, 1}, 4.0 / 48000);
    node.prepare({48000, 64, 16});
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
        ParameterEvent::make(14, cutoff_id, 20001),
        ParameterEvent::make(14, drive_id,
            std::numeric_limits<double>::quiet_NaN()).with_frame_offset(14)
    };
    const std::array<double, 16> hz{1000, 1000, 1250, 1500, 1375,
        1250, 1125, 1000, 2000, 2000, 1875, 1750, 1625, 1500, 1500, 1500};
    const std::array<double, 16> k{0.5, 0.5, 1, 1.5, 1.25, 1, 0.75, 0.5,
        2.5, 2.5, 2.25, 2, 1.75, 1.5, 1.5, 1.5};
    const std::array<double, 16> drive{1, 1, 1.5, 2, 1.75, 1.5, 1.25, 1,
        3, 3, 2.75, 2.5, 2.25, 2, 2, 2};
    std::vector<Frame> input(16), reference(16);
    for (FrameCount i = 0; i < 16; ++i) {
        input[i].x = i % 2 ? 0.25F : -0.125F;
        reference[i] = input[i];
        reference[i].x *= static_cast<Sample>(drive[i]);
        reference[i].hz = static_cast<Sample>(hz[i] - 1000);
        reference[i].k = static_cast<Sample>(k[i] - 0.5);
    }
    NonlinearLadderNode direct(2, {1000, 0.5, 1});
    direct.prepare({48000, 64, 16});
    const auto expected = render(direct, 7, reference);
    for (FrameCount block : {16, 7, 1}) {
        node.reset();
        GRAFITE_CHECK(render(node, block, input, changes) == expected);
        GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, cutoff_id) == 1500);
        GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, resonance_id) == 1.5);
        GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, drive_id) == 2);
    }
    node.reset();
    direct.reset();
    GRAFITE_CHECK(render(node, 7, input) == render(direct, 7, input));
    GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, drive_id) == 1);
}

void test_stress()
{
    const auto nan = std::numeric_limits<Sample>::quiet_NaN();
    const auto inf = std::numeric_limits<Sample>::infinity();
    const auto max = std::numeric_limits<Sample>::max();
    const std::array<Frame, 12> cases{{
        {0.1F, 0, 0, 0, 0}, {-2, 0, 1000, 0.5F, 1},
        {2, 0, 1000, -0.5F, -1}, {-0.25F, 0, -500, 1, 2},
        {max, 0, -1500, 6, 16}, {-max, 0, 0, -100, -16},
        {2, 0, 0, 100, 100}, {-2, 0, max, max, -100},
        {1, 0, nan, nan, 1}, {-1, 0, 1000, inf, nan},
        {0.5F, 0, 0, 0, inf}, {-0.5F, 0, 0, 0, -inf}
    }};
    // For G above 1/2, each stage's state is bounded by
    // max(1,G/(1-G))*its input bound. Four stages therefore
    // have a conservative bound tan(0.45*pi)^4 for |u|<=1.
    const double bound = std::pow(std::tan(0.45 * pi), 4);
    for (double rate : {8000.0, 44100.0, 48000.0, 96000.0}) {
        std::vector<Frame> x(4096);
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] = cases[(i + i / 17) % cases.size()];
        NonlinearLadderNode node(2, {1000, 3, 8});
        node.prepare({rate, 64, 16});
        const auto expected = render(node, 64, x);
        double peak = 0;
        for (const auto& y : expected) {
            GRAFITE_CHECK(y[1] == 0);
            GRAFITE_CHECK(std::abs(y[0]) <= bound + 0.01);
            peak = std::max(peak, static_cast<double>(std::abs(y[0])));
        }
        for (FrameCount block : {7, 1}) {
            node.reset();
            GRAFITE_CHECK(render(node, block, x) == expected);
        }
        // NaN/Inf control inputs must be exactly neutral.
        auto neutral = x;
        for (auto& f : neutral) {
            if (!std::isfinite(f.hz)) f.hz = 0;
            if (!std::isfinite(f.k)) f.k = 0;
            if (!std::isfinite(f.octave)) f.octave = 0;
        }
        node.reset();
        GRAFITE_CHECK(render(node, 64, neutral) == expected);
        for (std::size_t i = 0; i < 25; ++i) x[i].right = 0.25F;
        x[25].right = nan;
        x[50].right = inf;
        node.reset();
        const auto isolated = render(node, 7, x);
        GRAFITE_CHECK(isolated[24][1] != 0);
        for (std::size_t i = 0; i < isolated.size(); ++i) {
            GRAFITE_CHECK(isolated[i][0] == expected[i][0]);
            if (i >= 25) GRAFITE_CHECK(isolated[i][1] == 0);
        }
        std::cout << "nonlinear_stress_rate=" << rate
                  << " peak=" << peak << " theoretical_bound=" << bound << '\n';
    }
}

double benchmark(bool varying)
{
    constexpr FrameCount block = 512;
    constexpr unsigned repetitions = 2000;
    NonlinearLadderNode node(1, {1000, 3, 2});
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
    test_solver();
    test_small_signal();
    test_oscillation();
    test_harmonics_and_aliasing();
    test_events();
    test_stress();
    const double fixed = benchmark(false);
    const double active = benchmark(true);
    std::cout << "nonlinear_ladder_fixed_ns_per_sample=" << fixed
              << " nonlinear_ladder_active_ns_per_sample=" << active << '\n';
}
