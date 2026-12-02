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
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include "grafite/backend/coreaudio/coreaudio_output_backend.hpp"
#include "grafite/backend/coremidi/coremidi_input.hpp"
#include "grafite/io/engine_audio_processor.hpp"
#include "monophonic_voice.hpp"

using namespace grafite;
using namespace grafite::io;
using namespace grafite::backend::coremidi;

namespace {

/// Example-local metering on the audio thread; inspect after output stop.
class Meter final : public AudioProcessor {
public:
    explicit Meter(AudioProcessor& inner) : inner_(inner) {}

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        inner_.process(inputs, outputs, frames);
        for (auto out : outputs) {
            for (ChannelCount ch = 0; ch < out.channels(); ++ch) {
                for (FrameCount i = 0; i < frames; ++i) {
                    const double x = out(ch, i);
                    if (std::isfinite(x)) {
                        ++finite;
                        sum += x * x;
                        peak = std::max(peak, std::abs(x));
                    } else {
                        ++nonfinite;
                    }
                }
            }
        }
    }

    AudioProcessor& inner_;
    std::uint64_t finite = 0, nonfinite = 0;
    double sum = 0, peak = 0;
};

unsigned long integer(const char* value)
{
    std::size_t end = 0;
    const std::string text(value);
    const auto n = std::stoul(text, &end);
    if (end != text.size() || text.empty() || text[0] == '-') {
        throw std::invalid_argument("Invalid integer");
    }
    return n;
}

double ratio(const char* value)
{
    std::size_t end = 0;
    const std::string text(value);
    const auto n = std::stod(text, &end);
    if (end != text.size() || !std::isfinite(n) || n < 0 || n > 1) {
        throw std::invalid_argument("Gain must be in [0,1]");
    }
    return n;
}

}  // namespace

int main(int argc, char** argv)
try {
    const auto available = sources();
    if (argc == 1 || std::string(argv[1]) == "--list") {
        for (std::size_t i = 0; i < available.size(); ++i) {
            std::cout << i << ": " << available[i].name << '\n';
        }
        std::cout << "Usage: " << argv[0]
                  << " SOURCE_INDEX [SECONDS [GAIN [MIDI_CHANNEL_1_TO_16]]]\n";
        return 0;
    }
    if (argc > 5) {
        throw std::invalid_argument("Too many arguments");
    }
    const auto index = integer(argv[1]);
    const auto seconds = argc > 2 ? integer(argv[2]) : 30;
    const auto gain = argc > 3 ? ratio(argv[3]) : 0.1;
    const auto channel = argc > 4 ? integer(argv[4]) : 1;
    if (index >= available.size() || !seconds || seconds > 3600 ||
        !channel || channel > 16) {
        throw std::invalid_argument("Invalid source, duration or MIDI channel");
    }

    constexpr double rate = 48000;
    constexpr FrameCount block = 512;
    Graph graph;
    auto in = graph.add_event_input("MIDI");
    auto out = graph.add_audio_output("Stereo", 2);
    examples::connect_monophonic_voice(graph, in, out,
        static_cast<unsigned>(channel - 1), gain);
    Engine engine(std::move(graph).compile({rate, block, 256}));
    ProcessingClock clock(rate);
    EventIngress ingress(engine);
    ingress.attach_clock(clock);
    auto& queue = ingress.add_input(in, 4096);
    TimedMidiInput timed(clock, queue, block * 3);
    EngineAudioProcessor adapter(engine, {}, {out}, &ingress);
    Meter meter(adapter);
    CoreAudioOutputBackend audio(meter, rate, block);
    audio.start();
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(2);
    while (!clock.snapshot()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            throw std::runtime_error("No audio processing clock");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // MIDI is destroyed first even if a later control operation fails.
    CoreMidiInput midi(available[index].endpoint, timed);
    std::cout << "Playing " << available[index].name << ", channel "
              << channel << ", gain " << gain << ", " << seconds
              << " seconds. Release all keys before the end.\n" << std::flush;
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    midi.stop();
    // Allow normal lookahead, the default extrapolation limit and ADSR
    // release to elapse before stopping audio. This is not a hard drain
    // guarantee; pending events can remain if audio stops progressing.
    std::this_thread::sleep_for(std::chrono::milliseconds(1250));
    audio.stop();

    const auto s = midi.stats();
    const auto& p = s.packets;
    const auto q = queue.stats();
    const auto a = audio.diagnostics();
    std::cout << "midi_callbacks=" << s.callbacks
              << " busy_callbacks=" << s.busy_callbacks
              << " busy_packets=" << s.busy_packets
              << " packets=" << p.packets << " messages=" << p.messages
              << " accepted=" << p.accepted << " delivered=" << q.delivered
              << " late=" << q.late << " destination_drops=" << q.dropped
              << " fallback_packets=" << p.fallback_packets
              << " invalid=" << p.invalid_message
              << " clock_unavailable=" << p.clock_unavailable
              << " time_range=" << p.timestamp_out_of_range
              << " full=" << p.full << " out_of_order=" << p.out_of_order
              << " malformed=" << p.malformed
              << " sysex_bytes=" << p.skipped_sysex_bytes
              << " orphan_bytes=" << p.orphan_data_bytes
              << " cleanup_errors=" << s.cleanup_errors << '\n';
    std::cout << "audio_callbacks=" << a.callbacks
              << " requested_frames=" << a.requested_frames
              << " dsp_frames=" << engine.frame_position()
              << " invalid_output_callbacks=" << a.invalid_output_callbacks
              << " finite_samples=" << meter.finite
              << " nonfinite_samples=" << meter.nonfinite
              << " rms=" << (meter.finite ?
                  std::sqrt(meter.sum / meter.finite) : 0)
              << " peak=" << meter.peak << '\n';
    return s.cleanup_errors || a.invalid_output_callbacks || meter.nonfinite
        ? 1 : 0;
} catch (const std::exception& error) {
    std::cerr << "CoreMIDI synth: " << error.what() << '\n';
    return 1;
}
