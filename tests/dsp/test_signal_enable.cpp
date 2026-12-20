// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "grafite/dsp/signal_enable.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <vector>

using namespace grafite;
using namespace grafite::dsp;
using event::Event;
using event::ParameterEvent;
constexpr auto id = SignalEnableNode::enabled_id;

namespace {

std::vector<Sample> render(SignalEnableNode& node, FrameCount block,
                           const std::vector<Event>& changes = {})
{
    AudioBuffer input(2, block), output(2, block);
    std::array<ConstAudioBufferView, 1> in{input.view()};
    std::array<AudioBufferView, 1> out{output.view()};
    std::vector<Sample> result;
    for (FrameCount start = 0; start < 16;) {
        const auto n = std::min(block, 16 - start);
        std::vector<Event> local;
        for (const auto& event : changes)
            if (event.frame_offset() >= start && event.frame_offset() < start + n)
                local.push_back(event.with_frame_offset(event.frame_offset() - start));
        const std::array<event::ConstEventBufferView, 1> events{{
            {local.data(), local.size()}
        }};
        for (FrameCount i = 0; i < n; ++i) {
            input.view()(0, i) = 1;
            input.view()(1, i) = -2;
        }
        node.process(ProcessContext(0, start, in, out, events, {}));
        node.process(ProcessContext(n, start, in, out, events, {}));
        for (FrameCount i = 0; i < n; ++i) {
            GRAFITE_CHECK(out[0](1, i) == -2 * out[0](0, i));
            result.push_back(out[0](0, i));
        }
        start += n;
    }
    return result;
}

void transitions()
{
    SignalEnableNode node(2, 1, 4.0 / 48000);
    node.prepare({48000, 64, 16});
    const std::vector<Event> changes{
        ParameterEvent::make(2, id, 0),
        ParameterEvent::make(3, id, 0.5), // rejected
        ParameterEvent::make(4, id, 1),   // reverse from current level
        ParameterEvent::make(5, id, 0),
        ParameterEvent::make(5, id, 1),   // no restart
        ParameterEvent::make_initial(8, id, 0),
        ParameterEvent::make(10, id, 1),
        ParameterEvent::make(11, id, 2),  // rejected
        ParameterEvent::make(12, id, 1)
    };
    const std::vector<Sample> expected{1, 1, .75F, .5F, .625F, .75F, .875F, 1,
                                       0, 0, .25F, .5F, .75F, 1, 1, 1};
    for (FrameCount block : {16, 1, 7}) {
        node.reset();
        GRAFITE_CHECK(render(node, block, changes) == expected);
        GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, id) == 1);
    }
    node.reset();
    GRAFITE_CHECK(render(node, 7, {ParameterEvent::make(15, id, 0)}).back() == .75F);
    GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, id) == 0);
    node.reset();
    GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, id) == 1);
    GRAFITE_CHECK(render(node, 7) == std::vector<Sample>(16, 1));
}

void instant()
{
    SignalEnableNode node(2, 0, 0);
    node.prepare({44100, 64, 8});
    const auto actual = render(node, 7, {ParameterEvent::make(3, id, 1),
                                        ParameterEvent::make(9, id, 0)});
    for (FrameCount i = 0; i < actual.size(); ++i)
        GRAFITE_CHECK(actual[i] == (i >= 3 && i < 9 ? 1 : 0));
    node.reset();
    AudioBuffer input(2, 1), output(2, 1);
    input.view()(0, 0) = std::numeric_limits<Sample>::quiet_NaN();
    input.view()(1, 0) = std::numeric_limits<Sample>::infinity();
    std::array<ConstAudioBufferView, 1> in{input.view()};
    std::array<AudioBufferView, 1> out{output.view()};
    const std::array<event::ConstEventBufferView, 1> events{};
    node.process(ProcessContext(1, 0, in, out, events, {}));
    GRAFITE_CHECK(out[0](0, 0) == 0 && out[0](1, 0) == 0);
}

} // namespace

int main()
{
    transitions();
    instant();
}
