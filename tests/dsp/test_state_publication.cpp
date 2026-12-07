// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
//
// A modular C++ framework for real-time and offline audio/DSP processing.
// GRAFITE is designed as a flexible foundation for building modular,
// reusable, and interoperable audio applications and processing components.
//
// Copyright (c) 2026 GRAFITE contributors.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//
// This file is part of GRAFITE and is distributed under the terms of the
// GNU Lesser General Public License. See the LICENSE file for details.
// =============================================================================

#include "../support/check.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <stdexcept>
#include <thread>
#include <vector>

#include "grafite/control/latest_snapshot.hpp"
#include "grafite/core/engine.hpp"
#include "grafite/dsp/adsr.hpp"
#include "grafite/dsp/gain.hpp"
#include "grafite/dsp/polyphonic_voice.hpp"

using namespace grafite;
using namespace grafite::dsp;
using event::MidiEvent;
using event::ParameterEvent;

namespace {

struct Payload {
    std::uint64_t sequence = 0;
    std::array<std::uint64_t, 64> data{};
};

void test_mailbox()
{
    LatestSnapshot<Payload> box(Payload{});
    const auto write = [&](std::uint64_t n) {
        auto& payload = box.write_buffer();
        payload.sequence = n;
        payload.data.fill(n);
        box.publish();
    };
    const auto& initial = box.read();
    for (std::uint64_t n = 1; n <= 100; ++n) write(n);
    GRAFITE_CHECK(initial.sequence == 0 && initial.data.back() == 0);
    GRAFITE_CHECK(box.read().sequence == 100);
    GRAFITE_CHECK(box.read().sequence == 100);

    constexpr std::uint64_t end = 100000;
    std::atomic<bool> done{false};
    std::thread producer([&] {
        for (std::uint64_t n = 101; n <= end; ++n) write(n);
        done.store(true, std::memory_order_release);
    });
    bool valid = true;
    std::uint64_t previous = 100;
    do {
        const auto& value = box.read();
        const auto n = value.sequence;
        if (n < previous) valid = false;
        // Hold front across an opportunity for concurrent publication.
        std::this_thread::yield();
        for (auto v : value.data) if (v != n) valid = false;
        if (value.sequence != n) valid = false;
        previous = n;
    } while (!done.load(std::memory_order_acquire));
    producer.join();
    const auto& final = box.read();
    GRAFITE_CHECK(valid && final.sequence == end && final.data.back() == end);
}

constexpr ParameterId level_id{10};

void voice(Graph& g, const VoiceGraphPorts& ports)
{
    auto& env = g.add_node<AdsrNode>(AdsrSpec{0, 0, 1, 0.004});
    auto& gain = g.add_node<GainNode>(1, 1, 0.004);
    g.connect(ports.gate, env, AudioInputIndex{0});
    g.connect(env, AudioOutputIndex{0}, gain, AudioInputIndex{0});
    g.connect(ports.parameters.at(0), gain, EventInputIndex{0});
    g.connect(gain, AudioOutputIndex{0}, ports.audio);
    g.connect(env, AudioOutputIndex{1}, ports.complete);
}

void test_instrument()
{
    Graph g;
    const auto midi = g.add_event_input("MIDI");
    const auto control = g.add_event_input("Patch");
    const auto out = g.add_audio_output("Audio", 1);
    std::vector<VoiceParameterBus> buses{{"Level", {
        {{level_id, "level", "Level", "ratio", 0, 4, 1}, GainNode::gain_id}
    }}};
    auto& poly = g.add_node<PolyphonicVoiceNode>(voice, 1, 1, 0, 0.1, 2,
        std::move(buses), 0.004, VoiceMix::capacity, 0.003,
        VoiceOverlapSpec{1, 0.010});
    GRAFITE_CHECK(!poly.read_state());
    poly.enable_state_publication();
    GRAFITE_CHECK(poly.read_state()->parameters.size() == 2);
    g.connect(midi, poly, PolyphonicVoiceNode::midi_input);
    g.connect(control, poly, PolyphonicVoiceNode::parameter_input);
    g.connect(poly, AudioOutputIndex{0}, out);
    Engine engine(std::move(g).compile({1000, 32, 16}));
    const auto initial = *poly.read_state();
    GRAFITE_CHECK(initial.reset && initial.voices[0].phase == VoicePhase::idle);
    GRAFITE_CHECK(initial.voices[0].graph_id != initial.tails[0].graph_id);
    GRAFITE_CHECK(initial.parameters[1].id == level_id);
    GRAFITE_CHECK(initial.parameters[1].target == 1);

    const auto note = [&](unsigned status, unsigned a, unsigned b) {
        GRAFITE_CHECK(engine.event_input_buffer(midi).push(
            MidiEvent::make(0, status, a, b)));
    };
    const auto param = [&](ParameterId id, double target) {
        GRAFITE_CHECK(engine.event_input_buffer(control).push(
            ParameterEvent::make(0, id, target)));
    };

    note(0x90, 60, 127);
    param(PolyphonicVoiceNode::master_gain_id, 0.5);
    engine.process(1);
    const auto& held = *poly.read_state();
    GRAFITE_CHECK(!held.reset && held.frame_end == 1);
    GRAFITE_CHECK(held.parameters[0].target == 0.5);
    GRAFITE_CHECK(std::abs(held.master_gain_effective - 0.2) < 1e-12);
    GRAFITE_CHECK(held.voices[0].note == 60 && held.voices[0].pressed);
    const auto old_graph = held.voices[0].graph_id;
    const auto seq = held.sequence;

    engine.clear_event_inputs();
    note(0x90, 64, 100);
    param(level_id, 2);
    engine.process(1);
    // Producer cannot overwrite the reader-owned front.
    GRAFITE_CHECK(held.sequence == seq && held.voices[0].note == 60);
    const auto snapshot = *poly.read_state();
    GRAFITE_CHECK(snapshot.sequence > seq && snapshot.frame_end == 2);
    GRAFITE_CHECK(snapshot.parameters[1].target == 2);
    GRAFITE_CHECK(snapshot.voices[0].note == 64 &&
            snapshot.voices[0].graph_id != old_graph);
    GRAFITE_CHECK(snapshot.tails[0].graph_id == old_graph &&
            snapshot.tails[0].note == 60 && snapshot.tails[0].remaining == 9);
    GRAFITE_CHECK(snapshot.overlaps == 1 && snapshot.active_tails == 1);
    GRAFITE_CHECK(snapshot.stolen_debt == 1 && snapshot.allocation.steals == 1);

    engine.clear_event_inputs();
    note(0x90, 67, 80);
    engine.process(1);
    const auto fallback = *poly.read_state();
    GRAFITE_CHECK(fallback.overlap_fallbacks == 1 && fallback.sample_blends == 1);
    GRAFITE_CHECK(fallback.active_tails == 1 && fallback.voices[0].blend_remaining == 2);
    engine.clear_event_inputs();
    note(0xb0, 120, 0);
    engine.process(1);
    const auto killed = *poly.read_state();
    GRAFITE_CHECK(!killed.active_tails && !killed.pending_transitions &&
            !killed.stolen_debt && killed.voices[0].phase == VoicePhase::idle);
    GRAFITE_CHECK(killed.parameters[1].target == 2 && killed.overlaps == 1);
    engine.clear_event_inputs();
    engine.reset();
    const auto reset = *poly.read_state();
    GRAFITE_CHECK(reset.reset && reset.sequence > killed.sequence &&
            reset.frame_end == 0 && !reset.overlaps && !reset.active_tails);
    GRAFITE_CHECK(reset.parameters[0].target == 0.1 && reset.parameters[1].target == 1);
}

}  // namespace

int main()
{
    test_mailbox();
    test_instrument();
}
