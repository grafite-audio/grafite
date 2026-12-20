// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "grafite/dsp/noise.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <iostream>
#include <numbers>
#include <vector>

using namespace grafite;
using namespace grafite::dsp;
using event::Event;
using event::ParameterEvent;
constexpr auto color_id = NoiseNode::color_id;

namespace {

std::vector<Sample> render(NoiseNode& noise, FrameCount count, FrameCount block,
                           const std::vector<Event>& changes = {})
{
    AudioBuffer output(1, block);
    std::array<AudioBufferView, 1> out{output.view()};
    std::vector<Sample> result;
    result.reserve(count);
    for (FrameCount start = 0; start < count;) {
        const auto n = std::min(block, count - start);
        std::vector<Event> local;
        for (const auto& event : changes)
            if (event.frame_offset() >= start && event.frame_offset() < start + n)
                local.push_back(event.with_frame_offset(event.frame_offset() - start));
        const std::array<event::ConstEventBufferView, 1> events{{
            {local.data(), local.size()}
        }};
        noise.process(ProcessContext(0, start, {}, out, events, {}));
        noise.process(ProcessContext(n, start, {}, out, events, {}));
        for (FrameCount i = 0; i < n; ++i) {
            const auto v = out[0](0, i);
            GRAFITE_CHECK(std::isfinite(v) && std::abs(v) <= 1);
            result.push_back(v);
        }
        start += n;
    }
    return result;
}

void transitions()
{
    NoiseNode white(NoiseColor::white, 42), pink(NoiseColor::pink, 42);
    NoiseNode switched(NoiseColor::white, 42, 4.0 / 48000);
    for (auto* node : {&white, &pink, &switched}) node->prepare({48000, 64, 16});
    const auto w = render(white, 32, 32);
    const auto p = render(pink, 32, 32);
    // Pin the integer PRNG mapping and pink row schedule, not merely
    // equality of two executions of the same (possibly changed) code.
    const std::array<int, 8> expected_white{
        -7407070, -5512482, 4285369, 5835599, 7406183, 2351266, 1070620, -5804900};
    const std::array<int, 8> expected_pink{
        23059072, 19694386, 22286271, 27548873, 32520560, 28797452, 28248418, 31356015};
    for (std::size_t i = 0; i < expected_white.size(); ++i) {
        GRAFITE_CHECK(w[i] == static_cast<Sample>(expected_white[i] * 0x1p-23));
        GRAFITE_CHECK(p[i] == static_cast<Sample>(expected_pink[i] * 0x1p-27));
    }
    white.prepare({96000, 64, 16});
    pink.prepare({44100, 64, 16});
    GRAFITE_CHECK(w == render(white, 32, 7));
    GRAFITE_CHECK(p == render(pink, 32, 7));
    const std::vector<Event> events{
        ParameterEvent::make(2, color_id, 1),
        ParameterEvent::make(3, color_id, 0.5), // rejected
        ParameterEvent::make(4, color_id, 0),   // interrupted ramp
        ParameterEvent::make(5, color_id, 1),
        ParameterEvent::make(5, color_id, 0),   // no restart
        ParameterEvent::make_initial(8, color_id, 1),
        ParameterEvent::make(12, color_id, 0),
        ParameterEvent::make(13, color_id, 2),  // rejected
        ParameterEvent::make(14, color_id, 0)
    };
    const auto a = render(switched, 32, 32, events);
    GRAFITE_CHECK(switched.parameter_target(EventInputIndex{0}, color_id) == 0);
    const std::array<double, 8> blend{0, 0, .25, .5, .375, .25, .125, 0};
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double t = i < 8 ? blend[i] : i < 12 ? 1 :
            i < 16 ? 1 - (i - 11) * .25 : 0;
        GRAFITE_CHECK_NEAR(a[i], std::lerp(static_cast<double>(w[i]),
                                          static_cast<double>(p[i]), t), 1e-7);
    }
    for (FrameCount block : {1, 7, 17}) {
        switched.reset();
        GRAFITE_CHECK(a == render(switched, 32, block, events));
    }
    switched.reset();
    GRAFITE_CHECK(w == render(switched, 32, 7));
    NoiseNode instant(NoiseColor::white, 42, 0);
    instant.prepare({48000, 64, 16});
    const auto b = render(instant, 32, 7, {ParameterEvent::make(3, color_id, 1)});
    for (std::size_t i = 0; i < b.size(); ++i)
        GRAFITE_CHECK(b[i] == (i < 3 ? w[i] : p[i]));
}

// Test-only radix-2 FFT and averaged octave-band PSD. No DSP dependency.
constexpr std::size_t nfft = 4096;
using Spectrum = std::array<std::complex<double>, nfft>;

void fft(Spectrum& x)
{
    for (std::size_t i = 1, j = 0; i < nfft; ++i) {
        std::size_t bit = nfft / 2;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (std::size_t len = 2; len <= nfft; len *= 2) {
        const auto step = std::polar(1.0, -2 * std::numbers::pi_v<double> / len);
        for (std::size_t i = 0; i < nfft; i += len) {
            std::complex<double> w{1, 0};
            for (std::size_t j = 0; j < len / 2; ++j) {
                const auto a = x[i + j], b = w * x[i + j + len / 2];
                x[i + j] = a + b;
                x[i + j + len / 2] = a - b;
                w *= step;
            }
        }
    }
}

double spectral_slope(const std::vector<Sample>& x)
{
    std::array<double, 8> power{};
    Spectrum work{};
    for (std::size_t start = 0; start + nfft <= x.size(); start += nfft) {
        double mean = 0;
        for (std::size_t j = 0; j < nfft; ++j) mean += x[start + j];
        mean /= nfft;
        for (std::size_t j = 0; j < nfft; ++j)
            work[j] = (x[start + j] - mean) *
                (0.5 - 0.5 * std::cos(2 * std::numbers::pi_v<double> * j / (nfft - 1)));
        fft(work);
        for (std::size_t b = 0; b < power.size(); ++b) {
            const std::size_t lo = std::size_t{4} << b;
            for (std::size_t k = lo; k < 2 * lo; ++k)
                power[b] += std::norm(work[k]) / lo;
        }
    }
    double covariance = 0, variance = 0;
    for (std::size_t b = 0; b < power.size(); ++b) {
        GRAFITE_CHECK(power[b] > 0 && std::isfinite(power[b]));
        const double t = static_cast<double>(b) - 3.5;
        covariance += t * 10 * std::log10(power[b]);
        variance += t * t;
    }
    return covariance / variance;
}

void statistics(NoiseColor color, std::int64_t seed, double rate)
{
    NoiseNode node(color, seed);
    node.prepare({rate, 512, 16});
    const auto x = render(node, 32 * nfft, 512);
    node.reset();
    GRAFITE_CHECK(x == render(node, 32 * nfft, 127));
    node.prepare({rate, 512, 16});
    GRAFITE_CHECK(x == render(node, 32 * nfft, 512));
    double mean = 0, ms = 0, lag = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        mean += x[i];
        ms += static_cast<double>(x[i]) * x[i];
        if (i) lag += static_cast<double>(x[i]) * x[i - 1];
    }
    mean /= x.size();
    ms /= x.size();
    const double rms = std::sqrt(ms);
    const double correlation = (lag / (x.size() - 1) - mean * mean) /
                               (ms - mean * mean);
    const double slope = spectral_slope(x);
    if (color == NoiseColor::white) {
        GRAFITE_CHECK(std::abs(mean) < .02 && rms > .55 && rms < .60);
        GRAFITE_CHECK(std::abs(correlation) < .04 && std::abs(slope) < .5);
    } else {
        GRAFITE_CHECK(std::abs(mean) < .08 && rms > .10 && rms < .19);
        GRAFITE_CHECK(correlation > .70 && correlation < .96);
        GRAFITE_CHECK(slope > -3.8 && slope < -2.5);
    }
    std::cout << "seed=" << seed << " rate=" << rate
              << " color=" << static_cast<int>(color)
              << " mean=" << mean << " rms=" << rms
              << " lag1=" << correlation << " slope_db_oct=" << slope << '\n';
}

} // namespace

int main()
{
    transitions();
    NoiseNode a(NoiseColor::white, 0), b(NoiseColor::white, 1);
    a.prepare({48000, 64, 8});
    b.prepare({48000, 64, 8});
    GRAFITE_CHECK(render(a, 64, 1) != render(b, 64, 1));
    for (const auto color : {NoiseColor::white, NoiseColor::pink}) {
        statistics(color, 0, 44100);
        statistics(color, 42, 48000);
        statistics(color, 4294967295LL, 96000);
    }
}
