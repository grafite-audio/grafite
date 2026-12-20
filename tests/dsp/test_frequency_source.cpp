// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "grafite/dsp/frequency_source.hpp"
#include "grafite/dsp/dynamic_oscillator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

using namespace grafite;
using namespace grafite::dsp;
using event::Event;
using event::ParameterEvent;
constexpr auto mode = FrequencySourceNode::mode_id;
constexpr auto frequency = FrequencySourceNode::frequency_id;
constexpr auto range = FrequencySourceNode::range_id;

namespace {

std::vector<Sample> render(FrequencySourceNode& node,
                           const std::vector<Sample>& input, FrameCount block,
                           const std::vector<Event>& changes = {})
{
    AudioBuffer in(1, block), out(1, block);
    std::array<ConstAudioBufferView, 1> inputs{in.view()};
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

void endpoints()
{
    const std::vector<Sample> input{440, 880, 0, -1,
        std::numeric_limits<Sample>::quiet_NaN(),
        std::numeric_limits<Sample>::infinity(), 20000,
        std::numeric_limits<Sample>::max()};
    for (int fixed : {0, 1}) {
        for (int low : {0, 1}) {
            FrequencySourceNode node(fixed, 320, low);
            node.prepare({96000, 64, 16});
            const auto actual = render(node, input, 3);
            for (std::size_t i = 0; i < input.size(); ++i) {
                const auto hz = fixed ? 320.0 :
                    std::isfinite(input[i]) && input[i] >= 0 ? input[i] : 0;
                GRAFITE_CHECK(actual[i] == static_cast<Sample>(hz / (low ? 64 : 1)));
            }
        }
    }
}

void transitions()
{
    FrequencySourceNode node(0, 320, 0, 1.0 / 64, 4.0 / 48000);
    node.prepare({48000, 64, 16});
    const std::vector<Sample> input(20, 440);
    const std::vector<Event> changes{
        ParameterEvent::make(2, mode, 1),
        ParameterEvent::make(3, mode, 0.5), // rejected
        ParameterEvent::make(4, mode, 0),
        ParameterEvent::make(5, mode, 1),
        ParameterEvent::make(5, mode, 0),   // coalesce
        ParameterEvent::make_initial(8, mode, 1),
        ParameterEvent::make_initial(8, range, 1),
        ParameterEvent::make(10, frequency, 640),
        ParameterEvent::make(11, frequency, -1), // rejected
        ParameterEvent::make(12, frequency, 640),
        ParameterEvent::make(14, range, 0),
        ParameterEvent::make(15, range, 2) // rejected
    };
    const std::vector<Sample> expected{440, 440, 410, 380, 395, 410, 425, 440,
        5, 5, 6.25F, 7.5F, 8.75F, 10, 167.5F, 325, 482.5F, 640, 640, 640};
    for (FrameCount block : {20, 7, 1}) {
        node.reset();
        GRAFITE_CHECK(render(node, input, block, changes) == expected);
        GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, mode) == 1);
        GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, frequency) == 640);
        GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, range) == 0);
    }
    node.reset();
    GRAFITE_CHECK(render(node, input, 7) == input);

    // Independent frequency changes also settle while the input is selected.
    const auto hidden = render(node, input, 7, {
        ParameterEvent::make(1, frequency, 640),
        ParameterEvent::make_initial(8, mode, 1)});
    for (std::size_t i = 0; i < hidden.size(); ++i)
        GRAFITE_CHECK(hidden[i] == (i < 8 ? 440 : 640));

    // The sample-domain frequency trajectory drives a single oscillator.
    // Compare its sine output to an integrated phase, including transitions.
    DynamicOscillatorNode osc(1, DynamicWaveform::sine);
    osc.prepare({48000, 64, 16});
    AudioBuffer in(1, expected.size()), out(1, expected.size());
    std::array<ConstAudioBufferView, 1> inputs{in.view()};
    std::array<AudioBufferView, 1> outputs{out.view()};
    const std::array<event::ConstEventBufferView, 1> events{};
    for (std::size_t i = 0; i < expected.size(); ++i) in.view()(0, i) = expected[i];
    osc.process(ProcessContext(expected.size(), 0, inputs, outputs, events, {}));
    double phase = 0;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        GRAFITE_CHECK_NEAR(out.view()(0, i),
                           std::sin(2 * std::numbers::pi_v<double> * phase), 1e-6);
        phase += expected[i] / 48000.0;
        phase -= std::floor(phase);
    }
}

} // namespace

int main()
{
    endpoints();
    transitions();
}
