// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/synth/synth_runtime.hpp"
#include "../../apps/synth/null_driver.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

using namespace grafite;
using namespace grafite::app::synth;
using namespace std::chrono_literals;

namespace {
bool idle(const dsp::PolyphonicState& state)
{
    return !state.sustain && !state.active_tails &&
        !state.pending_transitions && !state.stolen_debt &&
        std::all_of(state.voices.begin(), state.voices.end(),
            [](const auto& voice) { return voice.phase == dsp::VoicePhase::idle; });
}

bool sounding(ConstAudioBufferView view)
{
    for (ChannelCount ch = 0; ch < view.channels(); ++ch)
        for (FrameCount i = 0; i < block; ++i)
            if (view(ch, i) != 0) return true;
    return false;
}

double cutoff(const dsp::PolyphonicState& state)
{
    for (const auto& p : state.parameters)
        if (p.id == filter_cutoff_id) return p.target;
    GRAFITE_CHECK(false);
    return 0;
}

void queue_cancellation()
{
    event::ScheduledEventQueue queue(3);
    const auto note = event::MidiEvent::make(0, 0x90, 60, 100);
    GRAFITE_CHECK(queue.submit(100, note) == event::SubmitResult::accepted);
    GRAFITE_CHECK(queue.submit(100, note) == event::SubmitResult::accepted);
    GRAFITE_CHECK(queue.submit(200, note) == event::SubmitResult::accepted);
    GRAFITE_CHECK(queue.submit(300, note) == event::SubmitResult::full);
    GRAFITE_CHECK(queue.discard_pending() == 3);
    GRAFITE_CHECK(queue.discard_pending() == 0);
    // Cancellation frees capacity but does not mutate producer history.
    GRAFITE_CHECK(queue.submit(199, note) == event::SubmitResult::out_of_order);
    FrameIndex adjustment = 0;
    GRAFITE_CHECK(queue.submit_at_or_after_previous(150, note, adjustment) ==
                  event::SubmitResult::accepted);
    GRAFITE_CHECK(adjustment == 50 && queue.discard_pending() == 1);
    const auto stats = queue.stats();
    GRAFITE_CHECK(!stats.delivered && !stats.late && !stats.dropped);
}

void deterministic()
{
    Options o;
    o.instruments = 2;
    o.voices = 1;
    o.reserve = 1;
    o.midi = 0; // physical source ownership, without opening a native device
    SynthRuntime synth(o);
    auto& a = synth.instrument(1);
    auto& b = synth.instrument(2);
    GRAFITE_CHECK(!a.virtual_midi() && b.virtual_midi());
    a.schedule_midi(0, 0xb0, 64, 127);
    a.schedule_note(0, 60, 100);
    a.schedule_note(128, 62, 100);
    a.schedule_note(256, 64, 100);
    for (unsigned i = 4; i < 4096; ++i)
        a.schedule_note(4 * block, 65, 100);
    a.schedule_parameter(0, filter_cutoff_id, 2000);
    a.schedule_parameter(2 * block, filter_cutoff_id, 2500);
    b.schedule_note(0, 67, 100);
    b.schedule_note(8 * block, 69, 100);

    const auto av = synth.host->diagnostic_audio(a.output_address());
    const auto bv = synth.host->diagnostic_audio(b.output_address());
    PanicProcessor processor(synth);
    RuntimeSession<NullDriver> session(*synth.host,
        std::make_unique<NullDriver>(processor, 2, block, rate, false));
    session.start();
    auto& driver = session.driver();
    driver.render(block);
    const auto& initial = a.state();
    GRAFITE_CHECK(initial.sustain && initial.active_tails > 0);
    GRAFITE_CHECK(sounding(av) && sounding(bv));
    const auto anchor = a.timed->snapshot();
    GRAFITE_CHECK(anchor.has_value());
    const std::array<std::uint8_t, 3> note{0x90, 66, 100};
    FrameIndex adjustment = 0;
    // Fill the four released ring entries: cancellation must work even
    // while no additional ordinary MIDI event can be accepted.
    for (unsigned i = 0; i < 4; ++i)
        GRAFITE_CHECK(a.timed->submit_ordered(anchor, anchor->host_time,
            note, adjustment) == MidiSubmitResult::accepted);
    GRAFITE_CHECK(a.timed->submit_ordered(anchor, anchor->host_time,
        note, adjustment) == MidiSubmitResult::full);

    synth.request_panic(1);
    synth.request_panic(1); // coalesce
    GRAFITE_CHECK(synth.panic_pending(1) && !synth.panic_pending(2));
    driver.render(0);
    GRAFITE_CHECK(synth.panic_pending(1));
    processor.process({}, {}, block);
    GRAFITE_CHECK(synth.panic_pending(1));
    driver.render(block);
    GRAFITE_CHECK(!synth.panic_pending());
    GRAFITE_CHECK(idle(a.state()) && !idle(b.state()));
    GRAFITE_CHECK(!sounding(av) && sounding(bv));
    const auto first = a.panic_stats();
    GRAFITE_CHECK(first.batches == 1 && first.discarded_midi == 4096);
    GRAFITE_CHECK(b.panic_stats().batches == 0);
    GRAFITE_CHECK(cutoff(a.state()) == 2000);

    driver.render(block);
    GRAFITE_CHECK(cutoff(a.state()) == 2500 && idle(a.state()));
    // A new physical-source publication after the boundary survives.
    const auto next = a.timed->snapshot();
    GRAFITE_CHECK(next.has_value());
    GRAFITE_CHECK(a.timed->submit_ordered(next, next->host_time,
        note, adjustment) == MidiSubmitResult::accepted);
    for (unsigned i = 0; i < 4; ++i) driver.render(block);
    GRAFITE_CHECK(!idle(a.state()) && sounding(av));

    synth.request_panic();
    GRAFITE_CHECK(synth.panic_pending(1) && synth.panic_pending(2));
    driver.render(block);
    GRAFITE_CHECK(!synth.panic_pending() && idle(a.state()) && idle(b.state()));
    GRAFITE_CHECK(!sounding(driver.output()));
    GRAFITE_CHECK(a.panic_stats().batches == 2 &&
                  a.panic_stats().discarded_midi == 4096);
    GRAFITE_CHECK(b.panic_stats().batches == 1 &&
                  b.panic_stats().discarded_midi == 1);
    driver.render(block);
    GRAFITE_CHECK(!sounding(driver.output()));
    session.stop();
    GRAFITE_CHECK(!a.midi_stats().dropped && !b.midi_stats().dropped);
}

void concurrent()
{
    Options o;
    o.instruments = 2;
    o.voices = 1;
    o.reserve = 0;
    o.midi = 0;
    SynthRuntime synth(o);
    auto& a = synth.instrument(1);
    PanicProcessor processor(synth);
    RuntimeSession<NullDriver> session(*synth.host,
        std::make_unique<NullDriver>(processor, 2, block, rate, false));
    session.start();
    auto& driver = session.driver();
    std::atomic<bool> stop{false};
    std::thread audio([&] {
        while (!stop.load(std::memory_order_acquire)) driver.render(block);
    });
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (!a.timed->snapshot()) {
        GRAFITE_CHECK(std::chrono::steady_clock::now() < deadline);
        std::this_thread::yield();
    }

    std::thread midi([&] {
        const std::array<std::uint8_t, 3> note{0x90, 60, 100};
        for (unsigned i = 0; i < 1000; ++i) {
            const auto anchor = a.timed->snapshot();
            if (!anchor) continue;
            FrameIndex adjustment = 0;
            const auto r = a.timed->submit_ordered(anchor, anchor->host_time,
                                                 note, adjustment);
            GRAFITE_CHECK(r == MidiSubmitResult::accepted ||
                          r == MidiSubmitResult::full);
            std::this_thread::yield();
        }
    });
    for (unsigned i = 0; i < 1000; ++i) {
        synth.request_panic(i % 3);
        (void)synth.panic_pending(1);
        (void)a.panic_stats();
        (void)a.state();
        std::this_thread::yield();
    }
    midi.join();
    // With no further MIDI publications, final global acknowledgement
    // guarantees that the most recent published prefix was cancelled.
    synth.request_panic();
    const auto final_deadline = std::chrono::steady_clock::now() + 5s;
    while (synth.panic_pending()) {
        GRAFITE_CHECK(std::chrono::steady_clock::now() < final_deadline);
        std::this_thread::yield();
    }
    GRAFITE_CHECK(idle(a.state()) && idle(synth.instrument(2).state()));
    GRAFITE_CHECK(a.panic_stats().batches > 0 &&
                  synth.instrument(2).panic_stats().batches > 0);
    stop.store(true, std::memory_order_release);
    audio.join();
    session.stop();
}
} // namespace

int main()
{
    queue_cancellation();
    deterministic();
    concurrent();
    std::cout << "grafite_synth panic PASS\n";
}
