// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "grafite/dsp/crossfade.hpp"
#include "grafite/dsp/pitch_modulation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

using namespace grafite;
using namespace grafite::dsp;
using event::Event;
using event::ParameterEvent;
constexpr auto id = CrossfadeNode::mix_id;

namespace {

std::vector<Sample> blend(CrossfadeNode& node, FrameCount block,
                          const std::vector<Event>& changes = {})
{
    AudioBuffer a(1, block), b(1, block), output(1, block);
    std::array<ConstAudioBufferView, 2> inputs{a.view(), b.view()};
    std::array<AudioBufferView, 1> outputs{output.view()};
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
            a.view()(0, i) = start + i == 15 ?
                std::numeric_limits<Sample>::quiet_NaN() : 1;
            b.view()(0, i) = -1;
        }
        node.process(ProcessContext(0, start, inputs, outputs, events, {}));
        node.process(ProcessContext(n, start, inputs, outputs, events, {}));
        for (FrameCount i = 0; i < n; ++i) result.push_back(output.view()(0, i));
        start += n;
    }
    return result;
}

void crossfade()
{
    CrossfadeNode node(0, 4.0 / 48000);
    node.prepare({48000, 64, 16});
    const std::vector<Event> changes{
        ParameterEvent::make(2, id, 1),
        ParameterEvent::make(3, id, -1), // rejected
        ParameterEvent::make(4, id, 0),  // reverse
        ParameterEvent::make(5, id, 1),
        ParameterEvent::make(5, id, 0),
        ParameterEvent::make_initial(8, id, 1),
        ParameterEvent::make(10, id, 0.5),
        ParameterEvent::make(12, id, 0.5),
        ParameterEvent::make(14, id, 2) // rejected
    };
    const std::vector<Sample> expected{1, 1, .5F, 0, .25F, .5F, .75F, 1,
        -1, -1, -.75F, -.5F, -.25F, 0, 0, -.5F};
    for (FrameCount block : {16, 7, 1}) {
        node.reset();
        GRAFITE_CHECK(blend(node, block, changes) == expected);
        GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, id) == 0.5);
    }
    node.reset();
    const auto reset = blend(node, 7);
    for (std::size_t i = 0; i < reset.size(); ++i)
        GRAFITE_CHECK(reset[i] == (i == 15 ? 0 : 1));
    CrossfadeNode other(1, 0);
    other.prepare({96000, 64, 16});
    GRAFITE_CHECK(blend(other, 7) == std::vector<Sample>(16, -1));
}

void pitch()
{
    const auto nan = std::numeric_limits<Sample>::quiet_NaN();
    const auto inf = std::numeric_limits<Sample>::infinity();
    const auto max = std::numeric_limits<Sample>::max();
    const std::vector<Sample> hz{440, 440, 440, 440, 440, 440, 440,
                                 440, 440, 0, -1, nan, inf, max, max, 440};
    const std::vector<Sample> cv{0, 12, -12, 24, -24, 100, -100,
                                 nan, inf, 12, 0, 0, 0, 0, 12, 7};
    const std::vector<Sample> expected{440, 880, 220, 1760, 110, 1760, 110,
                                       440, 440, 0, 0, 0, 0, max, 0,
                                       static_cast<Sample>(440 * std::exp2(7.0 / 12))};
    PitchModulationNode node;
    node.prepare({48000, 64, 16});
    for (FrameCount block : {16, 7, 1}) {
        AudioBuffer a(1, block), b(1, block), out(1, block);
        const std::array<ConstAudioBufferView, 2> inputs{a.view(), b.view()};
        const std::array<AudioBufferView, 1> outputs{out.view()};
        node.reset();
        for (FrameCount start = 0; start < hz.size();) {
            const auto n = std::min<FrameCount>(block, hz.size() - start);
            for (FrameCount i = 0; i < n; ++i) {
                a.view()(0, i) = hz[start + i];
                b.view()(0, i) = cv[start + i];
            }
            node.process(ProcessContext(0, start, inputs, outputs, {}, {}));
            node.process(ProcessContext(n, start, inputs, outputs, {}, {}));
            for (FrameCount i = 0; i < n; ++i)
                GRAFITE_CHECK(out.view()(0, i) == expected[start + i]);
            start += n;
        }
    }
}

} // namespace

int main()
{
    crossfade();
    pitch();
}
