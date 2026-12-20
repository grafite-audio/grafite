// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "grafite/dsp/linear_ladder.hpp"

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
constexpr auto cutoff_id = LinearLadderNode::cutoff_id;
constexpr auto resonance_id = LinearLadderNode::resonance_id;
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

    void process(LinearLadderNode& node, FrameCount n, FrameIndex start,
                 const std::vector<Event>& events = {})
    {
        const std::array<event::ConstEventBufferView, 1> event_views{{
            {events.data(), events.size()}
        }};
        node.process(ProcessContext(n, start, inputs, outputs, event_views, {}));
    }
};

std::vector<Stereo> render(LinearLadderNode& node, FrameCount block,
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

// Closed-loop transfer obtained from the bilinear transform of the
// continuous four-pole ladder, not the sample-update recurrence.
std::complex<double> theoretical(double rate, double cutoff,
                                 double k, double frequency)
{
    const double r = std::tan(pi * frequency / rate) /
        std::tan(pi * cutoff / rate);
    const std::complex<double> s{1, r};
    return 1.0 / (s * s * s * s + k);
}

std::complex<double> measure(double rate, double k, double frequency)
{
    constexpr FrameCount block = 64;
    constexpr double amplitude = 0.125;
    const auto window = static_cast<FrameCount>(rate / 4);
    LinearLadderNode node(1, {1000, k});
    node.prepare({rate, block, 16});
    Harness h(block, 1);
    std::complex<double> sum{};
    for (FrameCount start = 0; start < 2 * window;) {
        const auto n = std::min(block, 2 * window - start);
        for (FrameCount i = 0; i < n; ++i) {
            const double phase = 2 * pi * frequency * (start + i) / rate;
            h.set(i, {static_cast<Sample>(amplitude * std::cos(phase))});
        }
        h.process(node, n, start);
        for (FrameCount i = 0; i < n; ++i) {
            const double y = h.output.view()(0, i);
            GRAFITE_CHECK(std::isfinite(y));
            if (start + i >= window) {
                const double phase = 2 * pi * frequency * (start + i) / rate;
                sum += y * std::complex<double>(std::cos(phase), -std::sin(phase));
            }
        }
        start += n;
    }
    return sum * (2 / (amplitude * window));
}

void test_response()
{
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        for (double k : {0.0, 2.0, 3.8}) {
            for (double hz : {100.0, 1000.0, 4000.0, 8000.0}) {
                const auto expected = theoretical(rate, 1000, k, hz);
                const auto actual = measure(rate, k, hz);
                GRAFITE_CHECK_NEAR(std::abs(actual - expected), 0,
                                  2e-5 * std::abs(expected) + 2e-7);
                if (rate == 48000 && hz == 1000) {
                    GRAFITE_CHECK_NEAR(std::abs(actual), 1 / (4 - k), 2e-5);
                    std::cout << "ladder_at_pole_hz=1000 resonance=" << k
                              << " gain=" << std::abs(actual) << '\n';
                }
            }
        }
    }

    // Steady DC gain is 1/(1+k), with no gain compensation.
    for (double k : {0.0, 2.0, 3.8}) {
        LinearLadderNode node(2, {1000, k});
        node.prepare({48000, 64, 16});
        const auto y = render(node, 64, std::vector<Frame>(24000, {0.125F, 0}));
        GRAFITE_CHECK_NEAR(y.back()[0], 0.125 / (1 + k), 1e-6);
        GRAFITE_CHECK(y.back()[1] == 0);
        std::cout << "ladder_dc_resonance=" << k
                  << " gain=" << y.back()[0] / 0.125 << '\n';
    }

    // Analytic first sample of an impulse from rest: no hidden unit delay.
    LinearLadderNode node(2, {1000, 2});
    node.prepare({48000, 64, 16});
    const double g = std::tan(pi * 1000 / 48000);
    const double G = g / (1 + g);
    const double G4 = G * G * G * G;
    const auto impulse = render(node, 1, {{1, 0}});
    GRAFITE_CHECK_NEAR(impulse[0][0], G4 / (1 + 2 * G4), 1e-10);
}

void test_events()
{
    LinearLadderNode node(2, {1000, 0.5}, 4.0 / 48000);
    node.prepare({48000, 64, 16});
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    const std::vector<Event> changes{
        ParameterEvent::make(2, cutoff_id, 2000),
        ParameterEvent::make(2, resonance_id, 2.5),
        ParameterEvent::make(3, cutoff_id, 0),
        ParameterEvent::make(3, resonance_id, 4),
        ParameterEvent::make(4, cutoff_id, 1000),
        ParameterEvent::make(4, resonance_id, 0.5),
        ParameterEvent::make(5, cutoff_id, 2000),
        ParameterEvent::make(5, cutoff_id, 1000),
        ParameterEvent::make(5, resonance_id, 2.5),
        ParameterEvent::make(5, resonance_id, 0.5),
        ParameterEvent::make_initial(8, cutoff_id, 2000),
        ParameterEvent::make_initial(8, resonance_id, 2.5),
        ParameterEvent::make(10, cutoff_id, 1500),
        ParameterEvent::make(10, resonance_id, 1.5),
        ParameterEvent::make(12, cutoff_id, 1500),
        ParameterEvent::make(12, resonance_id, 1.5),
        ParameterEvent::make(14, cutoff_id, 20001),
        ParameterEvent::make(14, resonance_id, nan).with_frame_offset(14)
    };
    const std::array<double, 16> hz{1000, 1000, 1250, 1500, 1375,
        1250, 1125, 1000, 2000, 2000, 1875, 1750, 1625, 1500, 1500, 1500};
    const std::array<double, 16> k{0.5, 0.5, 1, 1.5, 1.25, 1, 0.75, 0.5,
        2.5, 2.5, 2.25, 2, 1.75, 1.5, 1.5, 1.5};
    std::vector<Frame> input(16), reference(16);
    for (FrameCount i = 0; i < 16; ++i) {
        input[i].x = i == 0 ? 1 : -0.02F;
        reference[i] = input[i];
        reference[i].hz = static_cast<Sample>(hz[i] - 1000);
        reference[i].k = static_cast<Sample>(k[i] - 0.5);
    }
    LinearLadderNode direct(2, {1000, 0.5});
    direct.prepare({48000, 64, 16});
    const auto expected = render(direct, 7, reference);
    for (FrameCount block : {16, 7, 1}) {
        node.reset();
        GRAFITE_CHECK(render(node, block, input, changes) == expected);
        GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, cutoff_id) == 1500);
        GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, resonance_id) == 1.5);
    }
    node.reset();
    direct.reset();
    GRAFITE_CHECK(render(node, 7, input) == render(direct, 7, input));
    GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, cutoff_id) == 1000);
    GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, resonance_id) == 0.5);
}

void test_modulation()
{
    const auto nan = std::numeric_limits<Sample>::quiet_NaN();
    const auto inf = std::numeric_limits<Sample>::infinity();
    const auto max = std::numeric_limits<Sample>::max();
    const std::array<Frame, 12> cases{{
        {0, 0, 0, 0, 0}, {0, 0, 1000, 0.25F, 1},
        {0, 0, 1000, -0.25F, -1}, {0, 0, -500, 1, 2},
        {0, 0, -1500, 3, 16}, {0, 0, 0, -100, -16},
        {0, 0, 0, 100, 100}, {0, 0, max, max, -100},
        {0, 0, nan, nan, 1}, {0, 0, 1000, inf, nan},
        {0, 0, 0, 0, inf}, {0, 0, 0, 0, -inf}
    }};
    for (double rate : {8000.0, 44100.0, 48000.0, 96000.0}) {
        std::vector<Frame> input(768);
        for (std::size_t i = 0; i < input.size(); ++i) {
            input[i] = cases[(i / 11) % cases.size()];
            input[i].x = i % 17 == 0 ? 0.5F : -0.02F;
        }
        auto reference = input;
        for (auto& f : reference) {
            double hz = 1000 + (std::isfinite(f.hz) ?
                                static_cast<double>(f.hz) : 0);
            if (hz > 0 && std::isfinite(f.octave))
                hz *= std::pow(2.0, std::clamp(
                    static_cast<double>(f.octave), -16.0, 16.0));
            f.hz = static_cast<Sample>(
                std::clamp(hz, 5.0, std::min(20000.0, 0.45 * rate)) - 1000);
            f.octave = 0;
        }
        LinearLadderNode node(2, {1000, 0.5});
        node.prepare({rate, 64, 16});
        const auto expected = render(node, 64, reference);
        for (FrameCount block : {64, 7, 1}) {
            node.reset();
            const auto actual = render(node, block, input);
            GRAFITE_CHECK(actual == expected);
            for (const auto& y : actual) GRAFITE_CHECK(y[1] == 0);
        }

        // Invalid audio resets only the affected channel, not the
        // coefficients or the state of a different channel.
        auto invalid = input;
        for (std::size_t i = 0; i < 25; ++i) invalid[i].right = 0.25F;
        invalid[25].right = nan;
        invalid[50].right = inf;
        node.reset();
        const auto isolated = render(node, 7, invalid);
        GRAFITE_CHECK(isolated[24][1] != 0);
        for (std::size_t i = 0; i < isolated.size(); ++i) {
            GRAFITE_CHECK(isolated[i][0] == expected[i][0]);
            if (i >= 25) GRAFITE_CHECK(isolated[i][1] == 0);
        }
    }
}

// Informational timing for fixed and audio-rate varying coefficients.
// Setup and signal generation are excluded; no timing threshold.
double benchmark(bool varying)
{
    constexpr FrameCount block = 512;
    constexpr unsigned repetitions = 2000;
    LinearLadderNode node(1, {1000, 2});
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
    test_response();
    test_events();
    test_modulation();
    const double fixed = benchmark(false);
    const double active = benchmark(true);
    std::cout << "linear_ladder_fixed_ns_per_sample=" << fixed
              << " linear_ladder_active_ns_per_sample=" << active << '\n';
}
