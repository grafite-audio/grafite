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

#include "grafite/backend/alsa/alsa_capture.hpp"
#include "grafite/backend/alsa/alsa_playback.hpp"
#include "multigraph_loopback_processor.hpp"
#include "output_level_processor.hpp"
#include "loopback_config.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <iomanip>
#include <limits>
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

// Monitoring is performed exclusively on the control thread.
struct RunningStats {
    std::uint64_t count = 0;
    double mean = 0.0;
    double m2 = 0.0;
    double minimum = std::numeric_limits<double>::infinity();
    double maximum = -std::numeric_limits<double>::infinity();

    void add(double value) noexcept
    {
        ++count;
        const double delta = value - mean;
        mean += delta / static_cast<double>(count);
        m2 += delta * (value - mean);
        minimum = std::min(minimum, value);
        maximum = std::max(maximum, value);
    }

    [[nodiscard]] double standard_deviation() const noexcept
    {
        return count > 1 ? std::sqrt(m2 / static_cast<double>(count - 1))
                         : 0.0;
    }
};

// Ordinary least-squares trend of window means, control thread only.
struct LinearTrend {
    std::uint64_t count = 0;
    double mean_time = 0.0;
    double mean_value = 0.0;
    double covariance = 0.0;
    double time_variance = 0.0;

    void add(double time, double value) noexcept
    {
        ++count;
        const double dt = time - mean_time;
        mean_time += dt / static_cast<double>(count);
        const double dv = value - mean_value;
        mean_value += dv / static_cast<double>(count);
        covariance += dt * (value - mean_value);
        time_variance += dt * (time - mean_time);
    }

    [[nodiscard]] double slope() const noexcept
    {
        return time_variance > 0.0 ? covariance / time_variance : 0.0;
    }
};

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
        examples::LoopbackConfig config;
        unsigned pcm_period = 512;
        unsigned pcm_buffer = 2048;
        unsigned seconds = 10;
        float gain = 0.1F;
        bool multigraph = false;
        bool monitor = false;
        bool compensate_drift = false;
        unsigned window_seconds = 10;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg(argv[i]);
            if (arg == "--multigraph") {
                multigraph = true;
            } else if (arg == "--monitor") {
                monitor = true;
            } else if (arg == "--drift") {
                compensate_drift = true;
            } else if (arg == "--help") {
                std::cout << "Usage: " << argv[0]
                          << " [--multigraph] [--monitor] [--drift]"
                          << " [--duration 1..600] [--window 1..600]"
                          << " [--gain 0..1] [--input PCM] [--output PCM]"
                          << examples::loopback_config_help
                          << " [--pcm-period frames] [--pcm-buffer frames]\n";
                return 0;
            } else if (i + 1 < argc &&
                       config.set_option(arg, argv[i + 1])) {
                ++i;
            } else if (i + 1 < argc && arg == "--pcm-period") {
                pcm_period = examples::parse_loopback_unsigned(
                    arg, argv[++i], 1, 8192
                );
            } else if (i + 1 < argc && arg == "--pcm-buffer") {
                pcm_buffer = examples::parse_loopback_unsigned(
                    arg, argv[++i], 2, 65536
                );
            } else if (i + 1 < argc && arg == "--duration") {
                seconds = parse_duration(argv[++i]);
            } else if (i + 1 < argc && arg == "--window") {
                window_seconds = parse_duration(argv[++i]);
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

        config.validate(compensate_drift);
        if (pcm_buffer <= pcm_period) {
            throw std::invalid_argument("PCM buffer must exceed period");
        }
        const auto input_rate = config.input_rate;
        const auto output_rate = config.output_rate;
        const auto block_size = config.block_size;
        const auto startup = config.fifo_target;
        const auto capacity = config.fifo_capacity;
        input_config.sample_rate = input_rate;
        output_config.sample_rate = output_rate;
        input_config.period_frames = output_config.period_frames = pcm_period;
        input_config.buffer_frames = output_config.buffer_frames = pcm_buffer;
        const auto frames = static_cast<std::uint64_t>(seconds) * output_rate;
        const auto capture_frames =
            static_cast<std::uint64_t>(seconds + 10) * input_rate;

        AudioRingBuffer ring(1, capacity);
        CaptureSink sink(ring);
        std::optional<FifoDriftController> drift;
        if (compensate_drift) {
            drift.emplace(
                static_cast<double>(input_rate) / output_rate, startup,
                300.0, 0.1, 1.0, 0.25
            );
        }
        RingBufferPlaybackProcessor source(
            ring, input_rate, output_rate, startup, 1.0F,
            ChannelRouting({0, 0}), drift
        );

        ProcessSpec spec;
        spec.sample_rate = output_rate;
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
        AlsaCapture input(input_config, sink, block_size, capture_frames);
        AlsaPlayback output(output_config, measured, block_size, frames);

        const auto capture_spec = input.stream_spec();
        const auto playback_spec = output.stream_spec();
        std::cout << "Capture/playback client rate: "
                  << capture_spec.sample_rate << " / "
                  << playback_spec.sample_rate
                  << "\nCapture/playback channels: "
                  << capture_spec.channels << " / " << playback_spec.channels
                  << "\nCapture/playback max block frames: "
                  << capture_spec.max_block_size << " / "
                  << playback_spec.max_block_size << '\n';

        std::cout << "Input PCM: " << input.config().device
                  << "\nOutput PCM: " << output.config().device
                  << "\nMode: " << (multigraph ? "domain" : "engine")
                  << "\nSRC mode: " << (compensate_drift ? "adaptive" : "fixed")
                  << "\nGain: " << gain
                  << "\nFIFO startup frames: " << startup
                  << "\nFIFO capacity frames: " << capacity
                  << "\nFIFO target (ms at input rate): "
                  << 1000.0 * startup / input_rate
                  << "\nRequested PCM period/buffer frames: "
                  << pcm_period << " / " << pcm_buffer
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
        using Clock = std::chrono::steady_clock;
        constexpr double warmup_seconds = 5.0;
        constexpr auto cadence = std::chrono::milliseconds(20);
        RunningStats occupancy_stats;
        RunningStats ppm_stats;
        RunningStats window_occupancy;
        RunningStats window_ppm;
        RunningStats window_times;
        LinearTrend occupancy_trend;
        double first_window_time = 0.0;
        double last_window_time = 0.0;
        double next_window_end = warmup_seconds + window_seconds;
        double next_report = 1.0;
        auto flush_window = [&] {
            if (window_occupancy.count == 0) {
                return;
            }
            occupancy_trend.add(window_times.mean, window_occupancy.mean);
            if (monitor) {
                std::cout << "window," << first_window_time << ','
                          << last_window_time << ','
                          << window_occupancy.count << ','
                          << window_occupancy.mean << ','
                          << window_occupancy.standard_deviation() << ','
                          << window_occupancy.minimum << ','
                          << window_occupancy.maximum << ','
                          << window_ppm.mean << ','
                          << window_ppm.standard_deviation() << ','
                          << window_ppm.minimum << ','
                          << window_ppm.maximum << '\n';
            }
            window_occupancy = {};
            window_ppm = {};
            window_times = {};
        };
        if (monitor) {
            std::cout << "sec,occupancy_frames,occupancy_ms,"
                      << "underflow_events,underflow_frames,"
                      << "recovery_events,drift_ppm\n"
                      << "window,first_sample_s,last_sample_s,samples,"
                      << "fifo_mean_frames,fifo_stddev_frames,"
                      << "fifo_min_frames,fifo_max_frames,"
                      << "drift_mean_ppm,drift_stddev_ppm,"
                      << "drift_min_ppm,drift_max_ppm\n";
        }

        const auto started = Clock::now();
        output.start();
        auto next_sample = started + cadence;
        // Observe only the transfer phase, not the final drain or stop.
        // Never read non-atomic diagnostics or level meters during streaming.
        while (!output.transfer_finished()) {
            std::this_thread::sleep_until(next_sample);
            if (output.transfer_finished()) {
                break;
            }
            const auto now = Clock::now();
            const double elapsed =
                std::chrono::duration<double>(now - started).count();
            const auto occupancy = ring.available_read();
            const double ppm = source.drift_correction_ppm();
            if (output.transfer_finished()) {
                break;
            }
            if (elapsed > warmup_seconds) {
                if (elapsed >= next_window_end) {
                    flush_window();
                    do {
                        next_window_end += window_seconds;
                    } while (elapsed >= next_window_end);
                }
                occupancy_stats.add(static_cast<double>(occupancy));
                ppm_stats.add(ppm);
                if (window_occupancy.count == 0) {
                    first_window_time = elapsed;
                }
                last_window_time = elapsed;
                window_occupancy.add(static_cast<double>(occupancy));
                window_ppm.add(ppm);
                window_times.add(elapsed);
            }
            if (monitor && elapsed >= next_report) {
                std::cout << std::fixed << std::setprecision(3)
                          << elapsed << ',' << occupancy << ','
                          << 1000.0 * occupancy / input_rate << ','
                          << source.underflow_events() << ','
                          << source.underflow_frames() << ','
                          << source.recovery_events() << ',' << ppm << '\n';
                next_report = std::floor(elapsed) + 1.0;
            }
            // Skip missed ticks rather than burst-sampling after a delay.
            next_sample += cadence;
            if (next_sample <= now) {
                next_sample = now + cadence;
            }
        }
        flush_window();
        output.wait();
        input.stop();

        std::cout << std::fixed << std::setprecision(3)
                  << "Monitoring samples (after 5 s): "
                  << occupancy_stats.count << '\n';
        if (occupancy_stats.count > 0) {
            std::cout << "FIFO mean (frames): " << occupancy_stats.mean
                      << "\nFIFO stddev (frames): "
                      << occupancy_stats.standard_deviation()
                      << "\nFIFO min/max (frames): "
                      << occupancy_stats.minimum << " / "
                      << occupancy_stats.maximum
                      << "\nDrift mean (ppm): " << ppm_stats.mean
                      << "\nDrift stddev (ppm): "
                      << ppm_stats.standard_deviation()
                      << "\nDrift min/max (ppm): " << ppm_stats.minimum
                      << " / " << ppm_stats.maximum
                      << "\nTrend windows: " << occupancy_trend.count
                      << '\n';
            if (occupancy_trend.count >= 2) {
                std::cout << "FIFO trend (frames/s): "
                          << occupancy_trend.slope()
                          << "\nFIFO residual trend (ppm at input rate): "
                          << occupancy_trend.slope() * 1e6 / input_rate << '\n';
            }
        }
        std::cout << "Final SRC correction (ppm): "
                  << source.drift_correction_ppm() << '\n'
                  << std::defaultfloat << std::setprecision(6);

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
