// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/grafited/session_runtime.hpp"
#include "../../apps/grafited/session_emergency.hpp"
#include "../../apps/grafited/session_applied_state.hpp"
#include "../../apps/common/service/output_mute.hpp"

#include <array>
#include <atomic>
#include <limits>
#include <map>
#include <thread>
#include <stdexcept>
#include <string>

namespace {
using grafite::daemon::SessionRuntime;

template<class Function>
void reject(Function fn, const std::string& message)
{
    try {
        fn();
    } catch (const std::invalid_argument& error) {
        GRAFITE_CHECK(std::string(error.what()).find(message) != std::string::npos);
        return;
    }
    GRAFITE_CHECK(false);
}
}  // namespace

int main(int argc, char** argv)
{
    GRAFITE_CHECK(argc == 2);
    const std::string path(argv[1]);
    {
        SessionRuntime s(path);
        GRAFITE_CHECK(s.midi.count("keyboard") == 1);
        GRAFITE_CHECK(s.native_midi.empty());
        GRAFITE_CHECK(s.parameters.count("parameter_control") == 1);
    }
    {
        // Ownership is testable without opening a native device.
        SessionRuntime s(path, {{"keyboard", 7}});
        GRAFITE_CHECK(s.native_bindings.at("keyboard") == 7);
        GRAFITE_CHECK(s.native_midi.count(7) == 1);
        GRAFITE_CHECK(s.midi.count("keyboard") == 0);
        GRAFITE_CHECK(s.parameters.count("parameter_control") == 1);

        // Simulate native and service producers through their actual
        // adapters, with an explicit clock anchor and offline processing.
        // Both event families must reach the DSP on their own queues.
        const auto frames = s.definition.processing.max_block_size;
        grafite::AudioBuffer audio(2, frames);
        std::array<grafite::AudioBufferView, 1> outputs{audio.view()};
        auto& processor = s.host().processor();
        processor.begin_render_batch(grafite::io::HostTime{1000000000});
        processor.process({}, outputs, frames);
        processor.end_render_batch();
        const auto anchor = s.host().clock().snapshot();
        GRAFITE_CHECK(anchor && anchor->frame == 0);
        const std::array<std::uint8_t, 3> note{0x90, 69, 100};
        GRAFITE_CHECK(s.native_midi.at(7)->submit(anchor->host_time,
            note) == grafite::io::MidiSubmitResult::accepted);
        const auto& d = s.built.resolved.parameter(
            {"voice", "parameters", "master_gain"});
        GRAFITE_CHECK(s.parameters.at("parameter_control")->submit_frame(
            3 * static_cast<grafite::FrameIndex>(frames), d.id, 0.125) ==
            grafite::io::ParameterSubmitResult::accepted);
        bool audible = false;
        for (unsigned block = 1; block <= 8; ++block) {
            processor.process({}, outputs, frames);
            for (grafite::FrameCount i = 0; i < frames; ++i)
                audible = audible || audio.view()(0, i) != 0;
        }
        GRAFITE_CHECK(audible);
        const auto& queues = s.built.runtime.event_queues;
        GRAFITE_CHECK(queues.at("keyboard")->stats().delivered == 1);
        GRAFITE_CHECK(queues.at("keyboard")->stats().late == 0);
        GRAFITE_CHECK(queues.at("keyboard")->stats().dropped == 0);
        GRAFITE_CHECK(queues.at("parameter_control")->stats().delivered == 2);
        GRAFITE_CHECK(queues.at("parameter_control")->stats().dropped == 0);
    }
    {
        // The service and two native sources share one graph input, never
        // one producer queue. Use source indices in reverse CLI order.
        SessionRuntime s(path, {}, {{"keyboard", 7}, {"keyboard", 2}});
        GRAFITE_CHECK(s.midi.count("keyboard") == 1);
        GRAFITE_CHECK(s.merged_indices("keyboard") == std::vector<unsigned>({2, 7}));
        GRAFITE_CHECK(s.native_midi.size() == 2 && s.merged_queues.size() == 2);
        const auto frames = s.definition.processing.max_block_size;
        grafite::AudioBuffer audio(2, frames);
        std::array<grafite::AudioBufferView, 1> outputs{audio.view()};
        auto& processor = s.host().processor();
        processor.begin_render_batch(grafite::io::HostTime{1000000000});
        processor.process({}, outputs, frames);
        processor.end_render_batch();
        const auto anchor = s.host().clock().snapshot();
        GRAFITE_CHECK(anchor && anchor->frame == 0);
        const std::array<std::uint8_t, 3> note{0x90, 69, 100};
        const std::array<std::uint8_t, 3> second{0x90, 72, 100};
        const std::array<std::uint8_t, 3> off{0x80, 72, 0};
        GRAFITE_CHECK(s.midi.at("keyboard")->submit(anchor->host_time, note) ==
            grafite::io::MidiSubmitResult::accepted);
        GRAFITE_CHECK(s.native_midi.at(2)->submit(anchor->host_time, second) ==
            grafite::io::MidiSubmitResult::accepted);
        GRAFITE_CHECK(s.native_midi.at(7)->submit(anchor->host_time, off) ==
            grafite::io::MidiSubmitResult::accepted);
        for (unsigned block = 1; block <= 8; ++block)
            processor.process({}, outputs, frames);
        const auto* primary = s.built.runtime.event_queues.at("keyboard");
        GRAFITE_CHECK(primary->stats().delivered == 1 && primary->stats().late == 0);
        for (const auto& [index, queue] : s.merged_queues) {
            (void)index;
            GRAFITE_CHECK(queue->stats().delivered == 1 && queue->stats().late == 0);
            GRAFITE_CHECK(queue->stats().dropped == 0);
        }
        GRAFITE_CHECK(primary->stats().dropped == 0);
    }
    {
        // A full producer queue cannot prevent host output mute. DSP and
        // merged source delivery continue with no physical device opened.
        SessionRuntime s(path, {}, {{"keyboard", 2}});
        const auto frames = s.definition.processing.max_block_size;
        grafite::AudioBuffer audio(2, frames);
        std::array<grafite::AudioBufferView, 1> outputs{audio.view()};
        grafite::app::service::OutputMute gate(
            s.host().processor(), frames, frames, s.inputs, s.outputs);
        gate.begin_render_batch(grafite::io::HostTime{1000000000});
        gate.process({}, outputs, frames);
        gate.end_render_batch();
        auto& queue = *s.built.runtime.event_queues.at("keyboard");
        const auto note = grafite::event::MidiEvent::make(0, 0x90, 69, 100);
        // Keep the full primary queue in the future, beyond this test.
        while (queue.submit(1000 * frames, note) ==
               grafite::event::SubmitResult::accepted) {}
        GRAFITE_CHECK(gate.request(true) == 1);
        gate.process({}, outputs, frames);
        GRAFITE_CHECK(!gate.state().pending() && gate.state().completed_muted);
        const auto anchor = s.host().clock().snapshot();
        GRAFITE_CHECK(anchor);
        const std::array<std::uint8_t, 3> bytes{0x90, 72, 100};
        GRAFITE_CHECK(s.native_midi.at(2)->submit(anchor->host_time, bytes) ==
            grafite::io::MidiSubmitResult::accepted);
        for (unsigned block = 0; block < 8; ++block) {
            gate.process({}, outputs, frames);
            for (grafite::FrameCount i = 0; i < frames; ++i)
                GRAFITE_CHECK(audio(0, i) == 0 && audio(1, i) == 0);
        }
        GRAFITE_CHECK(s.merged_queues.at(2)->stats().delivered == 1);
        GRAFITE_CHECK(queue.stats().delivered == 0);
        GRAFITE_CHECK(queue.submit(1000 * frames, note) ==
                      grafite::event::SubmitResult::full);
        GRAFITE_CHECK(gate.request(false) == 2);
        gate.process({}, outputs, frames);
        bool audible = false;
        for (grafite::FrameCount i = 0; i < frames; ++i)
            audible = audible || audio(0, i) != 0;
        GRAFITE_CHECK(audible && !gate.state().pending());
    }
    for (bool merged : {false, true}) {
        // Simulate a lost native note-off. Never erase a service prefix
        // just because a different producer exhausted its queue.
        std::map<std::string, unsigned> exclusive;
        std::multimap<std::string, unsigned> shared;
        if (merged) shared.emplace("keyboard", 7);
        else exclusive.emplace("keyboard", 7);
        SessionRuntime s(path, exclusive, shared);
        grafite::daemon::SessionEmergency emergency(s);
        emergency.monitor_ingress(s, "local.poly_synth");
        const auto frames = s.definition.processing.max_block_size;
        grafite::AudioBuffer audio(2, frames);
        std::array<grafite::AudioBufferView, 1> outputs{audio.view()};
        auto& input = *s.native_midi.at(7);
        using Result = grafite::io::MidiSubmitResult;
        const std::array<std::uint8_t, 3> note{0x90, 69, 100}, off{0x80, 69, 0};
        GRAFITE_CHECK(input.submit_frame(0, note) == Result::accepted);
        emergency.process({}, outputs, frames);
        bool audible = false;
        for (grafite::FrameCount i = 0; i < frames; ++i)
            audible = audible || audio(0, i) != 0;
        GRAFITE_CHECK(audible);
        const auto future = 4 * frames;
        if (merged)
            GRAFITE_CHECK(s.midi.at("keyboard")->submit_frame(future, note) == Result::accepted);
        for (unsigned i = 0; i < 256; ++i)
            GRAFITE_CHECK(input.submit_frame(future, note) == Result::accepted);
        GRAFITE_CHECK(input.submit_frame(future, off) == Result::full);
        emergency.process({}, outputs, 0);
        GRAFITE_CHECK(emergency.recoveries() == 0);
        emergency.process({}, outputs, frames);
        for (grafite::FrameCount i = 0; i < frames; ++i)
            GRAFITE_CHECK(audio(0, i) == 0 && audio(1, i) == 0);
        for (int i = 0; i < 3; ++i) emergency.process({}, outputs, frames);
        GRAFITE_CHECK(emergency.recoveries() == 1);
        GRAFITE_CHECK(s.built.runtime.event_queues.at("keyboard")->stats().delivered == 1);
        if (merged) {
            auto* source = s.merged_queues.at(7);
            GRAFITE_CHECK(source->stats().delivered == 1);
            // Both producers succeed, but their shared destination fills.
            for (unsigned i = 0; i < 256; ++i)
                GRAFITE_CHECK(s.midi.at("keyboard")->submit_frame(
                    5 * frames, note) == Result::accepted);
            GRAFITE_CHECK(input.submit_frame(5 * frames, off) == Result::accepted);
            emergency.process({}, outputs, frames);
            GRAFITE_CHECK(source->stats().dropped == 1);
            emergency.process({}, outputs, frames);
            GRAFITE_CHECK(emergency.recoveries() == 2);
            for (grafite::FrameCount i = 0; i < frames; ++i)
                GRAFITE_CHECK(audio(0, i) == 0 && audio(1, i) == 0);
        }
    }
    {
        // Explicit module capability and queue-scoped cancellation, with
        // independent native and service prefixes and untouched parameters.
        SessionRuntime s(path, {}, {{"keyboard", 2}});
        const auto frames = s.definition.processing.max_block_size;
        grafite::AudioBuffer audio(2, frames);
        std::array<grafite::AudioBufferView, 1> outputs{audio.view()};
        grafite::daemon::SessionEmergency emergency(s);
        grafite::app::service::OutputMute gate(
            emergency, frames, frames, s.inputs, s.outputs);
        auto& panic = *emergency.modules.at("voice").at("synth");
        auto& cancel = *emergency.queues.at("keyboard");
        auto& controls = *emergency.queues.at("parameter_control");
        GRAFITE_CHECK(panic.supported() && cancel.supported() && !controls.supported());
        GRAFITE_CHECK(!emergency.request(controls));
        auto& primary = *s.built.runtime.event_queues.at("keyboard");
        auto& native = *s.merged_queues.at(2);
        auto& params = *s.built.runtime.event_queues.at("parameter_control");
        const auto note = grafite::event::MidiEvent::make(0, 0x90, 69, 100);
        GRAFITE_CHECK(primary.submit(0, note) == grafite::event::SubmitResult::accepted);
        gate.process({}, outputs, frames);
        bool audible = false;
        for (unsigned block = 0; block < 4; ++block) {
            gate.process({}, outputs, frames);
            for (grafite::FrameCount i = 0; i < frames; ++i)
                audible = audible || audio(0, i) != 0;
        }
        GRAFITE_CHECK(audible);
        const auto& descriptor = s.built.resolved.parameter(
            {"voice", "parameters", "master_gain"});
        GRAFITE_CHECK(s.parameters.at("parameter_control")->submit_frame(
            5 * frames, descriptor.id, 0.125) == grafite::io::ParameterSubmitResult::accepted);
        const auto future = static_cast<grafite::FrameIndex>(100 * frames);
        GRAFITE_CHECK(primary.submit(future, note) == grafite::event::SubmitResult::accepted);
        GRAFITE_CHECK(native.submit(future, note) == grafite::event::SubmitResult::accepted);
        GRAFITE_CHECK(emergency.request(cancel) == 1);
        GRAFITE_CHECK(emergency.request(cancel) == 2);
        GRAFITE_CHECK(emergency.request(panic) == 1);
        gate.process({}, outputs, 0);
        GRAFITE_CHECK(cancel.state().pending() && panic.state().pending());
        std::array<grafite::AudioBufferView, 1> bad{{{nullptr, 2, frames, frames}}};
        gate.process({}, bad, frames);
        GRAFITE_CHECK(cancel.state().pending() && panic.state().pending());
        gate.process({}, outputs, frames);
        const auto c = cancel.state();
        GRAFITE_CHECK(!c.pending() && c.completion.completed_id == 2 &&
                      c.completion.discarded_events == 2 && c.completion.batches == 1);
        GRAFITE_CHECK(!panic.state().pending() && panic.state().completion.batches == 1);
        for (grafite::FrameCount i = 0; i < frames; ++i)
            GRAFITE_CHECK(audio(0, i) == 0 && audio(1, i) == 0);
        GRAFITE_CHECK(primary.stats().delivered == 1 && native.stats().delivered == 0);
        GRAFITE_CHECK(params.stats().delivered == 2);
        // Cancellation does not rewind producer watermarks or permanently
        // disable later submissions. Neither operation resets patch targets.
        GRAFITE_CHECK(primary.submit(future - 1, note) ==
                      grafite::event::SubmitResult::out_of_order);
        GRAFITE_CHECK(primary.submit(future, note) == grafite::event::SubmitResult::accepted);
        const auto applied = grafite::session::capture_applied_state(s.built);
        bool found = false;
        for (const auto& p : applied)
            if (p.address() == grafite::session::ParameterAddress{
                    "voice", "parameters", "master_gain"}) {
                GRAFITE_CHECK(p.value == 0.125);
                found = true;
            }
        GRAFITE_CHECK(found);
    }
    {
        // Independent producers can publish while the consumer discards
        // captured prefixes. Far-future frames make every accepted event
        // accountable as cancelled after the final request.
        SessionRuntime s(path, {}, {{"keyboard", 2}});
        const auto frames = s.definition.processing.max_block_size;
        grafite::AudioBuffer audio(2, frames);
        std::array<grafite::AudioBufferView, 1> outputs{audio.view()};
        grafite::daemon::SessionEmergency emergency(s);
        grafite::app::service::OutputMute gate(
            emergency, frames, frames, s.inputs, s.outputs);
        auto& cancel = *emergency.queues.at("keyboard");
        auto& panic = *emergency.modules.at("voice").at("synth");
        auto& primary = *s.built.runtime.event_queues.at("keyboard");
        auto& native = *s.merged_queues.at(2);
        const auto note = grafite::event::MidiEvent::make(0, 0x90, 69, 100);
        constexpr auto future = std::numeric_limits<grafite::FrameIndex>::max() / 2;
        std::atomic<bool> stop{false};
        unsigned primary_accepted = 0, native_accepted = 0;
        std::thread processing([&] {
            while (!stop.load(std::memory_order_acquire))
                gate.process({}, outputs, frames);
            gate.process({}, outputs, frames);
        });
        std::thread source([&] {
            for (unsigned i = 0; i < 1000; ++i) {
                const auto result = native.submit(future, note);
                GRAFITE_CHECK(result == grafite::event::SubmitResult::accepted ||
                              result == grafite::event::SubmitResult::full);
                if (result == grafite::event::SubmitResult::accepted) ++native_accepted;
            }
        });
        unsigned previous = 0;
        for (unsigned i = 0; i < 1000; ++i) {
            const auto result = primary.submit(future, note);
            GRAFITE_CHECK(result == grafite::event::SubmitResult::accepted ||
                          result == grafite::event::SubmitResult::full);
            if (result == grafite::event::SubmitResult::accepted) ++primary_accepted;
            const auto id = emergency.request(cancel);
            GRAFITE_CHECK(id && *id == i + 1);
            const auto state = cancel.state();
            GRAFITE_CHECK(state.completion.completed_id >= previous &&
                          state.completion.completed_id <= state.request_id);
            previous = state.completion.completed_id;
            GRAFITE_CHECK(emergency.request(panic));
        }
        source.join();
        const auto final_cancel = emergency.request(cancel);
        const auto final_panic = emergency.request(panic);
        stop.store(true, std::memory_order_release);
        processing.join();
        const auto state = cancel.state();
        GRAFITE_CHECK(final_cancel && state.completion.completed_id == *final_cancel);
        GRAFITE_CHECK(final_panic && panic.state().completion.completed_id == *final_panic);
        GRAFITE_CHECK(!state.pending() && !panic.state().pending());
        GRAFITE_CHECK(state.completion.discarded_events == primary_accepted + native_accepted);
        GRAFITE_CHECK(primary.stats().delivered == 0 && native.stats().delivered == 0);
        GRAFITE_CHECK(primary.stats().dropped == 0 && native.stats().dropped == 0);
    }
    {
        // Publication reflects actual DSP targets, not queued requests
        // or initial defaults. Use a short deterministic sample cadence.
        SessionRuntime s(path);
        const auto frames = s.definition.processing.max_block_size;
        grafite::AudioBuffer audio(2, frames);
        std::array<grafite::AudioBufferView, 1> outputs{audio.view()};
        grafite::daemon::SessionEmergency emergency(s);
        grafite::daemon::SessionAppliedState applied(s, emergency, 2 * frames);
        grafite::app::service::OutputMute gate(
            applied, frames, frames, s.inputs, s.outputs);
        const grafite::session::ParameterAddress key{
            "voice", "parameters", "master_gain"};
        const auto& descriptor = s.built.resolved.parameter(key);
        const auto& initial = applied.read();
        GRAFITE_CHECK(initial.sequence == 0 && initial.frame_end == 0);
        GRAFITE_CHECK(!applied.value(initial, key));
        GRAFITE_CHECK(s.parameters.at("parameter_control")->submit_frame(
            4 * frames, descriptor.id, 0.125) ==
            grafite::io::ParameterSubmitResult::accepted);
        gate.process({}, outputs, 0);
        GRAFITE_CHECK(applied.read().sequence == 0);
        gate.process({}, outputs, frames);
        const auto& first = applied.read();
        GRAFITE_CHECK(first.sequence == 1 && first.frame_end == frames);
        GRAFITE_CHECK(applied.value(first, key) == 0.04);
        gate.process({}, outputs, frames);
        GRAFITE_CHECK(applied.read().sequence == 1);
        std::array<grafite::AudioBufferView, 1> bad{{{nullptr, 2, frames, frames}}};
        gate.process({}, bad, frames);
        GRAFITE_CHECK(applied.read().sequence == 1);
        gate.process({}, outputs, frames);
        const auto& second = applied.read();
        GRAFITE_CHECK(second.sequence == 2 && second.frame_end == 3 * frames);
        GRAFITE_CHECK(applied.value(second, key) == 0.04);
        GRAFITE_CHECK(gate.request(true) == 1);
        gate.process({}, outputs, frames);
        GRAFITE_CHECK(applied.read().sequence == 2);
        gate.process({}, outputs, frames);
        const auto& third = applied.read();
        GRAFITE_CHECK(third.sequence == 3 && third.frame_end == 5 * frames);
        GRAFITE_CHECK(applied.value(third, key) == 0.125);
        GRAFITE_CHECK(gate.state().completed_muted);
        GRAFITE_CHECK(s.requested.at(key) == 0.04); // direct adapter, not HTTP

        // Fixed-shape latest-value publication remains safe with a fast
        // processing owner and a slower reader. No request or read of DSP
        // internals is performed by the control side during this loop.
        // Transfer the processing owner only while quiescent.
        std::atomic<bool> stop{false};
        std::thread processing([&] {
            while (!stop.load(std::memory_order_acquire))
                gate.process({}, outputs, frames);
            gate.process({}, outputs, frames);
            gate.process({}, outputs, frames);
        });
        std::uint64_t previous = 3;
        for (unsigned i = 0; i < 1000; ++i) {
            const auto& state = applied.read();
            GRAFITE_CHECK(state.sequence >= previous);
            GRAFITE_CHECK(state.frame_end == (2 * state.sequence - 1) * frames);
            GRAFITE_CHECK(applied.value(state, key) == 0.125);
            previous = state.sequence;
        }
        stop.store(true, std::memory_order_release);
        processing.join();
        const auto& last = applied.read();
        GRAFITE_CHECK(last.sequence > previous);
        GRAFITE_CHECK(last.frame_end <= s.host().stopped_frame_position());
        GRAFITE_CHECK(applied.value(last, key) == 0.125);
    }
    reject([&] { SessionRuntime s(path, {{"keyboard", 0}}, {{"keyboard", 1}}); },
           "Conflicting exclusive and merged MIDI binding");
    reject([&] { SessionRuntime s(path, {}, {{"keyboard", 0}, {"keyboard", 0}}); },
           "Duplicate native MIDI source index");
    reject([&] { SessionRuntime s(path, {}, {{"parameter_control", 0}}); },
           "Merged MIDI requires MIDI capability");
    reject([&] { SessionRuntime s(path, {}, {{"missing", 0}}); },
           "Unknown MIDI source queue");
    reject([&] {
        std::multimap<std::string, unsigned> sources;
        for (unsigned i = 0; i < 8; ++i) sources.emplace("keyboard", i);
        SessionRuntime s(path, {}, sources);
    }, "Merged MIDI source capacity limit");
    reject([&] { SessionRuntime s(path, {{"missing", 0}}); },
           "Unknown MIDI source queue");
    reject([&] { SessionRuntime s(path, {{"parameter_control", 0}}); },
           "Native MIDI requires a MIDI-only queue");
    return 0;
}
