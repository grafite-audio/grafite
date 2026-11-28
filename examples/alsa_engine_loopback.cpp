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

#include "alsa_capture.hpp"
#include "alsa_playback.hpp"
#include "multigraph_loopback_processor.hpp"
#include "output_level_processor.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "grafite/io/audio_ring_buffer.hpp"
#include "grafite/io/domain_audio_processor.hpp"
#include "grafite/io/ring_buffer_engine_processor.hpp"
#include "grafite/io/ring_buffer_playback_processor.hpp"

namespace {

using namespace grafite;
using namespace grafite::io;

class CaptureSink final : public AudioInputSink {
public:
    explicit CaptureSink(AudioRingBuffer& ring) : ring_(ring) {}

    void process_input(
        ConstAudioBufferView input, FrameCount frames
    ) noexcept override
    {
        for (ChannelCount ch = 0; ch < input.channels(); ++ch) {
            for (FrameCount i = 0; i < frames; ++i) {
                const double sample = input(ch, i);
                if (std::isfinite(sample)) {
                    energy += sample * sample;
                    peak = std::max(peak, std::abs(sample));
                    ++samples;
                } else {
                    ++nonfinite;
                }
            }
        }
        const auto written = ring_.write(input, frames);
        if (written != frames) {
            dropped += frames - written;
            ++overflows;
        }
    }

    // Read only after the capture worker has joined.
    std::uint64_t dropped = 0;
    std::uint64_t overflows = 0;
    std::uint64_t samples = 0;
    std::uint64_t nonfinite = 0;
    double energy = 0.0;
    double peak = 0.0;

    double rms() const noexcept
    {
        return samples == 0 ? 0.0 :
            std::sqrt(energy / static_cast<double>(samples));
    }

private:
    AudioRingBuffer& ring_;
};

unsigned parse_duration(std::string_view value)
{
    unsigned seconds = 0;
    const auto [end, error] = std::from_chars(
        value.data(), value.data() + value.size(), seconds
    );
    if (error != std::errc{} || end != value.data() + value.size() ||
        seconds == 0 || seconds > 600) {
        throw std::invalid_argument("Duration must be 1..600 seconds");
    }
    return seconds;
}

float parse_gain(const char* value)
{
    char* end = nullptr;
    errno = 0;
    const float gain = std::strtof(value, &end);
    if (errno != 0 || end == value || *end != '\0' ||
        !std::isfinite(gain) || gain < 0.0F || gain > 1.0F) {
        throw std::invalid_argument("Gain must be in [0, 1]");
    }
    return gain;
}

}  // namespace

int main(int argc, char* argv[])
{
    using namespace grafite;
    using namespace grafite::io;
    using namespace grafite::io::alsa;
    try {
        PcmConfig input_config;
        input_config.direction = Direction::capture;
        input_config.channels = 1;
        PcmConfig output_config;
        unsigned seconds = 10;
        float gain = 0.1F;
        bool multigraph = false;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg(argv[i]);
            if (arg == "--multigraph") {
                multigraph = true;
            } else if (arg == "--help") {
                std::cout << "Usage: " << argv[0]
                          << " [--multigraph] [--duration 1..600]"
                          << " [--gain 0..1] [--input PCM] [--output PCM]\n";
                return 0;
            } else if (i + 1 < argc && arg == "--duration") {
                seconds = parse_duration(argv[++i]);
            } else if (i + 1 < argc && arg == "--gain") {
                gain = parse_gain(argv[++i]);
            } else if (i + 1 < argc && arg == "--input") {
                input_config.device = argv[++i];
            } else if (i + 1 < argc && arg == "--output") {
                output_config.device = argv[++i];
            } else {
                throw std::invalid_argument("Unexpected or incomplete option");
            }
        }

        constexpr unsigned rate = 48000;
        constexpr FrameCount block_size = 512;
        constexpr FrameCount startup = 9600;
        constexpr FrameCount capacity = 48000;
        const auto frames = static_cast<std::uint64_t>(seconds) * rate;

        AudioRingBuffer ring(1, capacity);
        CaptureSink sink(ring);
        RingBufferPlaybackProcessor source(
            ring, rate, rate, startup, 1.0F, ChannelRouting({0, 0})
        );

        ProcessSpec spec;
        spec.sample_rate = rate;
        spec.max_block_size = block_size;
        std::optional<Engine> engine;
        std::optional<examples::MultigraphLoopback> domain;
        std::unique_ptr<AudioProcessor> dsp;
        if (multigraph) {
            domain.emplace(examples::make_multigraph_loopback(spec, gain));
            dsp = std::make_unique<DomainAudioProcessor>(
                domain->domain,
                std::vector<DomainAudioInputAddress>{domain->input},
                std::vector<DomainAudioOutputAddress>{domain->output}
            );
        } else {
            Graph graph;
            const auto in = graph.add_audio_input("Mic stereo", 2);
            const auto out = graph.add_audio_output("Speakers", 2);
            auto& node = graph.add_node<examples::GainNode>(2, gain);
            graph.connect(in, node, AudioInputIndex{0});
            graph.connect(node, AudioOutputIndex{0}, out);
            engine.emplace(std::move(graph).compile(spec));
            dsp = std::make_unique<EngineAudioProcessor>(
                *engine, std::vector<GraphAudioInputId>{in},
                std::vector<GraphAudioOutputId>{out}
            );
        }
        examples::OutputLevelProcessor measured_source(source);
        RingBufferEngineProcessor processor(measured_source, *dsp, block_size);
        examples::OutputLevelProcessor measured(processor);

        // Capture runs slightly longer than playback and is cancelled after
        // playback drains. Owners and borrowed buffers outlive both workers.
        AlsaCapture input(input_config, sink, block_size, frames + 10 * rate);
        AlsaPlayback output(output_config, measured, block_size, frames);

        std::cout << "Input PCM: " << input.config().device
                  << "\nOutput PCM: " << output.config().device
                  << "\nMode: " << (multigraph ? "domain" : "engine")
                  << "\nGain: " << gain
                  << "\nFIFO startup frames: " << startup
                  << "\nCapture/playback period frames: "
                  << input.config().period_frames << " / "
                  << output.config().period_frames
                  << "\nCapture/playback buffer frames: "
                  << input.config().buffer_frames << " / "
                  << output.config().buffer_frames
                  << "\nCAUTION: use headphones at low volume."
                  << "\nPriming capture FIFO..." << std::endl;
        input.start();
        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::seconds(5);
        while (ring.available_read() < startup &&
               std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        const auto initial_occupancy = ring.available_read();
        if (initial_occupancy < startup) {
            input.stop();
            const auto d = input.diagnostics();
            std::cerr << "Capture FIFO startup timed out; PCM error: "
                      << d.error << ", captured frames: "
                      << d.captured_frames << '\n';
            return 1;
        }
        std::cout << "FIFO before playback: " << initial_occupancy
                  << "\nStarting " << seconds
                  << " seconds of loopback..." << std::endl;
        output.start();
        output.wait();
        input.stop();

        const auto in = input.diagnostics();
        const auto out = output.diagnostics();
        const auto timeline = multigraph ? domain->domain.frame_position() :
            engine->frame_position();
        std::cout << "Captured frames: " << in.captured_frames
                  << "\nDelivered frames: " << in.delivered_frames
                  << "\nCapture XRUN events: " << in.xruns
                  << "\nCapture recovery events: " << in.recoveries
                  << "\nCapture PCM error: " << in.error
                  << "\nCapture cleanup error: " << in.cleanup_error
                  << "\nCapture cancelled: " << std::boolalpha << in.cancelled
                  << "\nRequested playback frames: " << out.requested_frames
                  << "\nProcessed frames: " << out.processed_frames
                  << "\nWritten frames: " << out.written_frames
                  << "\nDSP timeline frames: " << timeline
                  << "\nPlayback XRUN events: " << out.xruns
                  << "\nPlayback recovery events: " << out.recoveries
                  << "\nPlayback PCM error: " << out.error
                  << "\nPlayback cleanup error: " << out.cleanup_error
                  << "\nPlayback drained: " << out.drained
                  << "\nFIFO dropped frames: " << sink.dropped
                  << "\nFIFO overflow callbacks: " << sink.overflows
                  << "\nFIFO underflow events: " << source.underflow_events()
                  << "\nFIFO underflow frames: " << source.underflow_frames()
                  << "\nFIFO recovery events: " << source.recovery_events()
                  << "\nFIFO peak observed frames: " << source.peak_occupancy()
                  << "\nFIFO remaining frames: " << ring.available_read()
                  << "\nInput level samples: " << sink.samples
                  << "\nInput nonfinite samples: " << sink.nonfinite
                  << "\nInput RMS: " << sink.rms()
                  << "\nInput Peak: " << sink.peak
                  << "\nPre-DSP level samples: " << measured_source.samples()
                  << "\nPre-DSP nonfinite samples: "
                  << measured_source.nonfinite()
                  << "\nPre-DSP RMS: " << measured_source.rms()
                  << "\nPre-DSP Peak: " << measured_source.peak()
                  << "\nOutput level samples: " << measured.samples()
                  << "\nOutput nonfinite samples: " << measured.nonfinite()
                  << "\nOutput RMS: " << measured.rms()
                  << "\nOutput Peak: " << measured.peak() << '\n';

        // Silence can be valid. Hardware listening and all XRUN/FIFO
        // counters must be checked separately from structural accounting.
        return in.error == 0 && in.cleanup_error == 0 &&
               in.captured_frames == in.delivered_frames &&
               out.error == 0 && out.cleanup_error == 0 && out.drained &&
               out.requested_frames == out.processed_frames &&
               out.processed_frames == out.written_frames &&
               timeline == out.processed_frames &&
               sink.nonfinite == 0 && sink.samples == in.delivered_frames &&
               measured_source.nonfinite() == 0 &&
               measured_source.samples() == 2 * timeline &&
               measured.nonfinite() == 0 &&
               measured.samples() == 2 * timeline &&
               sink.dropped == 0 && source.underflow_frames() == 0 &&
               in.xruns == 0 && out.xruns == 0 ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "ALSA loopback failed: " << error.what() << '\n';
        return 1;
    }
}
