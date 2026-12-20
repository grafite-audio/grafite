// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "grafite/dsp/adsr.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <limits>
#include <vector>

using namespace grafite;
using namespace grafite::dsp;
using event::Event;
using event::ParameterEvent;

namespace {

using Result = std::array<Sample, 2>;

std::vector<Result> render(AdsrNode& node, const std::vector<Sample>& mode,
                           FrameCount block, bool kill = false)
{
    AudioBuffer gate(1, block), emergency(1, block), retrigger(1, block),
        release(1, block), envelope(1, block), complete(1, block);
    const std::array<ConstAudioBufferView, 4> inputs{
        gate.view(), emergency.view(), retrigger.view(), release.view()};
    std::array<AudioBufferView, 2> outputs{envelope.view(), complete.view()};
    const std::array<event::ConstEventBufferView, 1> events{};
    std::vector<Result> y;
    for (FrameCount n = 0; n < mode.size();) {
        const auto count = std::min(block, static_cast<FrameCount>(mode.size() - n));
        for (FrameCount i = 0; i < count; ++i) {
            const auto frame = n + i;
            gate(0, i) = frame < 10 || (frame >= 20 && frame < 24) ? 1 : 0;
            emergency(0, i) = kill && (frame == 12 || frame == 22) ? 1 : 0;
            retrigger(0, i) = frame == 21 ? 1 : 0;
            release(0, i) = mode[frame];
        }
        const auto views = std::span<const ConstAudioBufferView>(inputs)
            .first(node.has_port(AudioInputIndex{3}) ? 4 : 3);
        node.process(ProcessContext(0, n, views, outputs, events, {}));
        node.process(ProcessContext(count, n, views, outputs, events, {}));
        for (FrameCount i = 0; i < count; ++i) {
            y.push_back({envelope(0, i), complete(0, i)});
        }
        n += count;
    }
    return y;
}

void test_release()
{
    constexpr AdsrSpec spec{0.002, 0.004, 0.5, 0.008};
    AdsrNode node(spec, true, true);
    node.prepare({1000, 64, 16});
    AdsrNode original(spec, true);
    original.prepare({1000, 64, 16});
    const std::vector<Sample> independent(40);
    GRAFITE_CHECK(render(node, independent, 7) ==
                  render(original, independent, 7));
    for (Sample code : {0.0F, 1.0F, 2.0F}) {
        std::vector<Sample> modes(40, code);
        node.reset();
        const auto expected = render(node, modes, 64);
        const FrameCount release_frames = code == 0 ? 8 : code == 1 ? 5 : 4;
        for (FrameCount n = 0; n < 10; ++n)
            GRAFITE_CHECK(expected[n][1] == 0);
        GRAFITE_CHECK_NEAR(expected[9][0], 0.5, 1e-7);
        for (FrameCount n = 10; n < 20; ++n) {
            const double level = 0.5 * std::max(0.0,
                1.0 - static_cast<double>(n - 9) / release_frames);
            GRAFITE_CHECK_NEAR(expected[n][0], level, 1e-7);
            GRAFITE_CHECK(expected[n][1] ==
                (n >= 9 + release_frames ? 1.0F : 0.0F));
        }
        for (FrameCount block : {7, 1}) {
            node.reset();
            GRAFITE_CHECK(render(node, modes, block) == expected);
        }
        // Change during the first release, and restore before second
        // gate fall. The active duration is latched at the gate edge.
        modes[11] = code == 0 ? 2 : 0;
        modes[12] = modes[11];
        node.reset();
        GRAFITE_CHECK(render(node, modes, 7) == expected);
        node.reset();
        const auto killed = render(node, modes, 7, true);
        GRAFITE_CHECK(killed[12][0] == 0 && killed[12][1] == 1);
        GRAFITE_CHECK_NEAR(killed[22][0], 0.5, 1e-7);
        GRAFITE_CHECK(killed[22][1] == 0);
    }
    // Invalid CV values and unconnected zero select independent mode.
    for (Sample code : {-1.0F, 0.5F, 3.0F,
                        std::numeric_limits<Sample>::quiet_NaN(),
                        std::numeric_limits<Sample>::infinity()}) {
        node.reset();
        original.reset();
        GRAFITE_CHECK(render(node, std::vector<Sample>(40, code), 7) ==
                      render(original, independent, 7));
    }
    AdsrNode zero({0, 0, 0.5, 0}, true, true);
    zero.prepare({1000, 64, 16});
    const auto instant = render(zero, std::vector<Sample>(40, 2), 7);
    GRAFITE_CHECK(instant[10][0] == 0 && instant[10][1] == 1);

    // Time scaling uses the sample rate, not block size.
    AdsrState state({0, 0, 1, 0.1});
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        state.prepare({rate, 64, 16});
        GRAFITE_CHECK(state.next(1) == 1);
        const auto frames = static_cast<unsigned>(std::round(0.005 * rate));
        for (unsigned i = 0; i < frames; ++i) {
            const auto y = state.next(0, false, ReleaseMode::off);
            GRAFITE_CHECK_NEAR(y, 1.0 - (i + 1.0) / frames, 1e-7);
            GRAFITE_CHECK(state.idle() == (i + 1 == frames));
        }
    }
}

void test_source()
{
    ReleaseModeNode node;
    node.prepare({48000, 16, 16});
    AudioBuffer audio(1, 16);
    std::array<AudioBufferView, 1> output{audio.view()};
    constexpr auto id = ReleaseModeNode::mode_id;
    const std::vector<Event> changes{
        ParameterEvent::make(2, id, 2),
        ParameterEvent::make(3, id, 0.5),
        ParameterEvent::make(4, id, 1),
        ParameterEvent::make(4, id, 0),
        ParameterEvent::make_initial(6, id, 1),
        ParameterEvent::make(7, id, 3)
    };
    const std::array<event::ConstEventBufferView, 1> events{{
        {changes.data(), changes.size()}
    }};
    node.process(ProcessContext(0, 0, {}, output, events, {}));
    GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, id) == 0);
    node.process(ProcessContext(8, 0, {}, output, events, {}));
    const std::array<Sample, 8> expected{0, 0, 2, 2, 0, 0, 1, 1};
    for (FrameCount i = 0; i < expected.size(); ++i)
        GRAFITE_CHECK(audio(0, i) == expected[i]);
    GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, id) == 1);
    node.reset();
    GRAFITE_CHECK(node.parameter_target(EventInputIndex{0}, id) == 0);
}

} // namespace

int main()
{
    test_release();
    test_source();
}
