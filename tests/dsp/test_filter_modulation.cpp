// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "grafite/dsp/frequency_tracking.hpp"
#include "grafite/dsp/state_variable_filter.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <span>
#include <vector>

using namespace grafite;
using namespace grafite::dsp;
using event::Event;
using event::ParameterEvent;
constexpr auto depth_id = FrequencyTrackingNode::depth_id;

namespace {

std::vector<Sample> tracking(FrequencyTrackingNode& node,
                             const std::vector<Sample>& input, FrameCount block,
                             const std::vector<Event>& changes = {})
{
    AudioBuffer in(1, block), out(1, block);
    const std::array<ConstAudioBufferView, 1> inputs{in.view()};
    std::array<AudioBufferView, 1> outputs{out.view()};
    std::vector<Sample> result;
    for (FrameCount start = 0; start < input.size();) {
        const auto n = std::min<FrameCount>(block, input.size() - start);
        std::vector<Event> local;
        for (const auto& event : changes)
            if (event.frame_offset() >= start && event.frame_offset() < start + n)
                local.push_back(event.with_frame_offset(event.frame_offset() - start));
        const std::array<event::ConstEventBufferView, 1> events{{
            {local.data(), local.size()}
        }};
        for (FrameCount i = 0; i < n; ++i) in.view()(0, i) = input[start + i];
        node.process(ProcessContext(0, start, inputs, outputs, events, {}));
        node.process(ProcessContext(n, start, inputs, outputs, events, {}));
        for (FrameCount i = 0; i < n; ++i) result.push_back(out.view()(0, i));
        start += n;
    }
    return result;
}

void test_tracking()
{
    const auto nan = std::numeric_limits<Sample>::quiet_NaN();
    const auto inf = std::numeric_limits<Sample>::infinity();
    const std::vector<Sample> hz{220, 440, 880, 1760, 0, -1, nan, inf,
        std::numeric_limits<Sample>::max(), std::numeric_limits<Sample>::min()};
    const std::vector<Sample> full{-1, 0, 1, 2, 0, 0, 0, 0, 16, -16};
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        for (double depth : {0.0, 1.0 / 3, 2.0 / 3, 1.0}) {
            FrequencyTrackingNode node(440, depth);
            node.prepare({rate, 64, 16});
            const auto actual = tracking(node, hz, 3);
            for (std::size_t i = 0; i < hz.size(); ++i)
                GRAFITE_CHECK(actual[i] == static_cast<Sample>(depth * full[i]));
        }
    }
    FrequencyTrackingNode node(440, 0, 4.0 / 48000);
    node.prepare({48000, 64, 16});
    const std::vector<Sample> input(16, 880);
    const std::vector<Event> changes{
        ParameterEvent::make(2, depth_id, 1),
        ParameterEvent::make(3, depth_id, -1),
        ParameterEvent::make(4, depth_id, 0),
        ParameterEvent::make(5, depth_id, 1),
        ParameterEvent::make(5, depth_id, 0),
        ParameterEvent::make_initial(8, depth_id, 1),
        ParameterEvent::make(10, depth_id, 0.5),
        ParameterEvent::make(12, depth_id, 0.5),
        ParameterEvent::make(14, depth_id, 2)
    };
    const std::vector<Sample> expected{0, 0, .25F, .5F, .375F, .25F, .125F, 0,
        1, 1, .875F, .75F, .625F, .5F, .5F, .5F};
    for (FrameCount block : {16, 7, 1}) {
        node.reset();
        GRAFITE_CHECK(tracking(node, input, block, changes) == expected);
        GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, depth_id) == 0.5);
    }
    node.reset();
    GRAFITE_CHECK(tracking(node, input, 7) == std::vector<Sample>(16, 0));
    FrequencyTrackingNode shifted(220, 1);
    shifted.prepare({48000, 64, 16});
    GRAFITE_CHECK(tracking(shifted, {440, nan, 440, 110}, 1) ==
                  (std::vector<Sample>{1, 0, 1, -1}));
}

struct Modulation { Sample additive, q, octaves; };

std::vector<Sample> filter_render(FilterMode mode, bool logarithmic,
                                  bool equivalent, FrameCount block,
                                  const std::vector<Modulation>& cv)
{
    StateVariableFilterNode node(2, {mode, 1000, 0.8}, 0, logarithmic);
    node.prepare({48000, 64, 16});
    AudioBuffer audio(2, block), cutoff(1, block), q(1, block),
        octaves(1, block), out(2, block);
    const std::array<ConstAudioBufferView, 4> inputs{
        audio.view(), cutoff.view(), q.view(), octaves.view()};
    std::array<AudioBufferView, 1> outputs{out.view()};
    const std::array<event::ConstEventBufferView, 1> events{};
    const auto ports = std::span<const ConstAudioBufferView>(
        inputs.data(), logarithmic ? 4 : 3);
    std::vector<Sample> result;
    for (FrameCount start = 0; start < cv.size();) {
        const auto n = std::min<FrameCount>(block, cv.size() - start);
        for (FrameCount i = 0; i < n; ++i) {
            const auto t = start + i;
            const auto& m = cv[t];
            audio.view()(0, i) = t % 17 == 0 ? 0.5F : -0.02F;
            audio.view()(1, i) = 0;
            cutoff.view()(0, i) = m.additive;
            q.view()(0, i) = m.q;
            octaves.view()(0, i) = m.octaves;
            if (equivalent) {
                double hz = 1000 + (std::isfinite(m.additive) ?
                                     static_cast<double>(m.additive) : 0);
                if (hz > 0 && std::isfinite(m.octaves))
                    hz *= std::pow(2.0, std::clamp(
                        static_cast<double>(m.octaves), -16.0, 16.0));
                cutoff.view()(0, i) = static_cast<Sample>(
                    std::clamp(hz, 5.0, 20000.0) - 1000);
            }
        }
        node.process(ProcessContext(0, start, ports, outputs, events, {}));
        node.process(ProcessContext(n, start, ports, outputs, events, {}));
        for (FrameCount i = 0; i < n; ++i) {
            GRAFITE_CHECK(std::isfinite(out.view()(0, i)));
            GRAFITE_CHECK(out.view()(1, i) == 0);
            result.push_back(out.view()(0, i));
        }
        start += n;
    }
    return result;
}

void test_filter()
{
    const auto nan = std::numeric_limits<Sample>::quiet_NaN();
    const auto inf = std::numeric_limits<Sample>::infinity();
    const auto max = std::numeric_limits<Sample>::max();
    const std::array<Modulation, 12> cases{{
        {0, 0, 0}, {1000, 0, 1}, {1000, 0.2F, -1},
        {-500, -0.1F, 2}, {-1500, 0, 16}, {0, 0, -16},
        {0, 0, 100}, {max, max, -100}, {nan, nan, 1},
        {1000, inf, nan}, {0, 0, inf}, {0, 0, -inf}
    }};
    std::vector<Modulation> cv(768);
    for (std::size_t i = 0; i < cv.size(); ++i)
        cv[i] = cases[(i / 11) % cases.size()];
    auto neutral = cv;
    for (auto& m : neutral) m.octaves = 0;
    for (auto mode : {FilterMode::lowpass, FilterMode::highpass,
                      FilterMode::bandpass, FilterMode::notch}) {
        GRAFITE_CHECK(filter_render(mode, true, false, 64, neutral) ==
                      filter_render(mode, false, false, 64, neutral));
        const auto expected = filter_render(mode, false, true, 64, cv);
        const auto actual = filter_render(mode, true, false, 64, cv);
        GRAFITE_CHECK(actual == expected);
        GRAFITE_CHECK(actual == filter_render(mode, true, false, 7, cv));
        GRAFITE_CHECK(actual == filter_render(mode, true, false, 1, cv));
    }
}

// Informational offline kernel measurement, without a timing assertion.
double benchmark(bool logarithmic, bool active)
{
    constexpr FrameCount block = 512;
    constexpr unsigned repetitions = 2000;
    StateVariableFilterNode node(1, {FilterMode::lowpass, 1000, 0.8},
                                 0, logarithmic);
    node.prepare({48000, block, 16});
    AudioBuffer signal(1, block), additive(1, block), q(1, block),
        octaves(1, block), out(1, block);
    for (FrameCount i = 0; i < block; ++i) {
        signal.view()(0, i) = static_cast<Sample>(
            std::sin(2 * std::numbers::pi_v<double> * i / block));
        additive.view()(0, i) = q.view()(0, i) = 0;
        octaves.view()(0, i) = active ? signal.view()(0, i) : 0;
    }
    const std::array<ConstAudioBufferView, 4> inputs{
        signal.view(), additive.view(), q.view(), octaves.view()};
    std::array<AudioBufferView, 1> outputs{out.view()};
    const std::array<event::ConstEventBufferView, 1> events{};
    const auto ports = std::span<const ConstAudioBufferView>(
        inputs.data(), logarithmic ? 4 : 3);
    const ProcessContext context(block, 0, ports, outputs, events, {});
    for (unsigned i = 0; i < 10; ++i) node.process(context);
    const auto start = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < repetitions; ++i) node.process(context);
    const auto stop = std::chrono::steady_clock::now();
    GRAFITE_CHECK(std::isfinite(out.view()(0, block - 1)));
    return std::chrono::duration<double, std::nano>(stop - start).count() /
        (repetitions * static_cast<double>(block));
}

} // namespace

int main()
{
    test_tracking();
    test_filter();
    const double legacy = benchmark(false, false);
    const double neutral = benchmark(true, false);
    const double active = benchmark(true, true);
    std::cout << "svf_legacy_ns_per_sample=" << legacy
              << " modulated_svf_neutral_ns_per_sample=" << neutral
              << " modulated_svf_active_ns_per_sample=" << active << '\n';
}
