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

#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include "grafite/backend/alsa/alsa_midi_input.hpp"
#include "grafite/core/graph.hpp"
#include "grafite/io/engine_audio_processor.hpp"

using namespace grafite;
using namespace grafite::io;
using namespace grafite::event;
using namespace grafite::backend::alsa;

namespace {
class Relay final : public Node {
public:
    Relay()
    {
        (void)add_event_input();
        (void)add_event_output();
    }
    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.event_input(EventInputIndex{0});
        auto output = context.event_output(EventOutputIndex{0});
        for (std::size_t i = 0; i < input.size(); ++i) {
            (void)output.push(input[i]);
        }
    }
};
}

int main(int argc, char** argv)
try {
    const auto available = midi_sources();
    if (argc == 1 || std::string(argv[1]) == "--list") {
        for (std::size_t i = 0; i < available.size(); ++i) {
            std::cout << i << ": " << available[i].address.client << ":"
                      << available[i].address.port << " " << available[i].name << '\n';
        }
        std::cout << "Usage: " << argv[0] << " SOURCE_INDEX [SECONDS]\n";
        return 0;
    }
    if (argc > 3) {
        throw std::invalid_argument("Expected SOURCE_INDEX [SECONDS]");
    }
    const auto parse = [](const char* value) {
        std::size_t end = 0;
        const std::string text(value);
        const auto n = std::stoul(text, &end);
        if (end != text.size() || text.empty() || text[0] == '-') {
            throw std::invalid_argument("Invalid integer");
        }
        return n;
    };
    const auto index = parse(argv[1]);
    const auto seconds = argc == 3 ? parse(argv[2]) : 15;
    if (index >= available.size() || seconds == 0 || seconds > 3600) {
        throw std::invalid_argument("Invalid source or duration");
    }
    constexpr FrameCount block = 480;
    Graph graph;
    auto in = graph.add_event_input("MIDI");
    auto out = graph.add_event_output("MIDI monitor");
    auto& relay = graph.add_node<Relay>();
    graph.connect(in, relay, EventInputIndex{0});
    graph.connect(relay, EventOutputIndex{0}, out);
    Engine engine(std::move(graph).compile({48000, block, 256}));
    ProcessingClock clock(48000);
    EventIngress ingress(engine);
    ingress.attach_clock(clock);
    auto& queue = ingress.add_input(in, 4096);
    TimedMidiInput midi(clock, queue, block * 3);
    EngineAudioProcessor adapter(engine, {}, {}, &ingress);
    // Initial clock observation before connecting the source.
    adapter.process({}, {}, block);
    AlsaMidiInput backend(available[index].address, midi);
    std::cout << "Listening to " << available[index].name
              << " (paced DSP monitor; no audio device)\n";
    auto deadline = std::chrono::steady_clock::now();
    for (unsigned long i = 0; i < seconds * 100; ++i) {
        deadline += std::chrono::milliseconds(10);
        std::this_thread::sleep_until(deadline);
        const auto start = engine.frame_position();
        adapter.process({}, {}, block);
        const auto& events = engine.event_output_buffer(out);
        for (std::size_t j = 0; j < events.size(); ++j) {
            const auto& event = events[j];
            std::cout << "frame " << start + event.frame_offset() << ":";
            for (std::size_t k = 0; k < MidiEvent::size(event); ++k) {
                std::cout << ' ' << std::hex
                          << static_cast<unsigned>(MidiEvent::byte(event, k));
            }
            std::cout << std::dec << '\n';
        }
    }
    backend.stop();
    // Drain normal lookahead and any accepted future events within the
    // default one-second extrapolation limit after producer shutdown.
    for (unsigned i = 0; i < 104; ++i) {
        adapter.process({}, {}, block);
    }
    const auto s = backend.stats();
    const auto q = queue.stats();
    std::cout << "received=" << s.received
              << " unsupported=" << s.unsupported
              << " foreign=" << s.foreign
              << " arrival_timestamps=" << s.arrival_timestamps
              << " accepted=" << s.accepted << " invalid=" << s.invalid
              << " clock_unavailable=" << s.clock_unavailable
              << " time_range=" << s.time_range
              << " full=" << s.full << " out_of_order=" << s.out_of_order
              << " timing_adjustments=" << s.timing_adjustments
              << " max_adjustment_frames=" << s.max_adjustment_frames
              << " last_rejected_status=" << s.last_rejected_status
              << " last_rejected_data1=" << s.last_rejected_data1
              << " last_rejected_data2=" << s.last_rejected_data2
              << " overruns=" << s.overruns << " error=" << s.error
              << " delivered=" << q.delivered << " late=" << q.late
              << " destination_drops=" << q.dropped
              << " cleanup_errors=" << s.cleanup_errors << '\n';
    return s.error || s.cleanup_errors || s.overruns || s.invalid ||
           s.clock_unavailable || s.time_range || s.full || s.out_of_order ||
           q.late || q.dropped || q.delivered != s.accepted ? 1 : 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
