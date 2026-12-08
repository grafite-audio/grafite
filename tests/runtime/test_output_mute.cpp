// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/common/service/output_mute.hpp"

#include <array>
#include <atomic>
#include <limits>
#include <thread>

using namespace grafite;
using grafite::app::service::OutputMute;

namespace {
class Source final : public io::AudioProcessor {
public:
    void begin_render_batch(std::optional<io::HostTime> t) noexcept override
    { ++begins; anchor = t; }
    void end_render_batch() noexcept override { ++ends; }

    void process(std::span<const ConstAudioBufferView>,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        ++calls;
        for (auto out : outputs)
            for (ChannelCount c = 0; c < out.channels(); ++c)
                for (FrameCount i = 0; i < frames; ++i)
                    out(c, i) = nonfinite ?
                        std::numeric_limits<Sample>::quiet_NaN() : 1.0F;
    }

    unsigned calls = 0, begins = 0, ends = 0;
    bool nonfinite = false;
    std::optional<io::HostTime> anchor;
};

void deterministic()
{
    Source source;
    OutputMute gate(source, 8, 4, {}, {2, 1});
    AudioBuffer a(2, 10), b(1, 10);
    std::array<AudioBufferView, 2> out{a.view(), b.view()};
    a(0, 8) = b(0, 8) = 123;
    auto check = [&](FrameCount i, Sample expected) {
        GRAFITE_CHECK(a(0, i) == expected && a(1, i) == expected &&
                      b(0, i) == expected);
    };
    gate.begin_render_batch(123);
    gate.process({}, out, 8);
    gate.end_render_batch();
    GRAFITE_CHECK(source.begins == 1 && source.ends == 1 && source.anchor == 123);
    check(0, 1); check(7, 1);
    GRAFITE_CHECK(gate.request(true) == 1);
    GRAFITE_CHECK(gate.request(true) == 1);
    gate.process({}, out, 0);
    GRAFITE_CHECK(source.calls == 1 && gate.state().pending());
    std::array<AudioBufferView, 2> invalid{a.view(), {nullptr, 1, 10, 10}};
    gate.process({}, invalid, 4);
    GRAFITE_CHECK(gate.invalid_blocks() == 1 && source.calls == 1);
    GRAFITE_CHECK(gate.state().pending() && a(0, 0) == 0);
    gate.process({}, out, 9);
    GRAFITE_CHECK(gate.invalid_blocks() == 2 && source.calls == 1);
    gate.process({}, out, 2);
    check(0, 0.75F); check(1, 0.5F);
    GRAFITE_CHECK(gate.state().pending() && !gate.state().completed_muted);
    gate.process({}, out, 4);
    check(0, 0.25F); check(1, 0); check(3, 0);
    GRAFITE_CHECK(!gate.state().pending() && gate.state().completed_muted);
    source.nonfinite = true;
    gate.process({}, out, 8);
    check(0, 0); check(7, 0);
    GRAFITE_CHECK(source.calls == 4 && a(0, 8) == 0 && b(0, 8) == 0);
    // Previous invalid oversized block cleared the declared prefix 9;
    // a valid call must not modify a fresh sentinel outside its prefix.
    a(0, 8) = b(0, 8) = 123;
    source.nonfinite = false;
    GRAFITE_CHECK(gate.request(false) == 2);
    gate.process({}, out, 2);
    check(0, 0.25F); check(1, 0.5F);
    GRAFITE_CHECK(gate.state().pending());
    GRAFITE_CHECK(gate.request(true) == 3);
    gate.process({}, out, 4);
    check(0, 0.375F); check(1, 0.25F); check(2, 0.125F); check(3, 0);
    GRAFITE_CHECK(gate.state().completed_id == 3 && !gate.state().pending());
    GRAFITE_CHECK(gate.request(false) == 4);
    gate.process({}, out, 8);
    check(0, 0.25F); check(3, 1); check(7, 1);
    GRAFITE_CHECK(!gate.state().pending() && !gate.state().completed_muted);
    GRAFITE_CHECK(a(0, 8) == 123 && b(0, 8) == 123);
    // Supersede an unseen request, and acknowledge only the latest target.
    GRAFITE_CHECK(gate.request(true) == 5 && gate.request(false) == 6);
    gate.process({}, out, 1);
    check(0, 1);
    GRAFITE_CHECK(gate.state().completed_id == 6);
    // No output bus is a valid event-only host.
    OutputMute event_only(source, 8, 4, {}, {});
    GRAFITE_CHECK(event_only.request(true) == 1);
    event_only.process({}, {}, 4);
    GRAFITE_CHECK(event_only.state().completed_muted);
}

void concurrent()
{
    Source source;
    OutputMute gate(source, 8, 4, {}, {1});
    AudioBuffer audio(1, 8);
    std::array<AudioBufferView, 1> out{audio.view()};
    std::atomic<bool> stop{false};
    std::thread processing([&] {
        while (!stop.load(std::memory_order_acquire))
            gate.process({}, out, 8);
        // The final request is visible after acquiring stop. The first
        // block may contain the tail of the attenuation ramp; only its
        // final sample must be silent. The next block is entirely muted.
        gate.process({}, out, 8);
        GRAFITE_CHECK(audio(0, 7) == 0);
        GRAFITE_CHECK(!gate.state().pending() && gate.state().completed_muted);
        gate.process({}, out, 8);
    });
    OutputMute::Command last = 0;
    for (unsigned i = 0; i < 10000; ++i) {
        const auto id = gate.request((i & 1u) == 0);
        const auto state = gate.state();
        GRAFITE_CHECK(id && *id == state.request_id);
        GRAFITE_CHECK(state.completed_id >= last &&
                      state.completed_id <= state.request_id);
        last = state.completed_id;
    }
    const auto id = gate.request(true);
    stop.store(true, std::memory_order_release);
    processing.join();
    GRAFITE_CHECK(id && gate.state().completed_id == *id);
    GRAFITE_CHECK(!gate.state().pending() && gate.state().completed_muted);
    for (FrameCount i = 0; i < 8; ++i) GRAFITE_CHECK(audio(0, i) == 0);
}
} // namespace

int main()
{
    deterministic();
    concurrent();
}
