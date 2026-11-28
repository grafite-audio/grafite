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

#include "alsa_playback.hpp"
#include "output_level_processor.hpp"
#include "wav_gain_processor.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "grafite/io/domain_audio_processor.hpp"

namespace {

using namespace grafite;

class SineNode final : public Node {
public:
    explicit SineNode(FrameIndex total_frames)
        : output_(add_audio_output(2)), total_frames_(total_frames)
    {
    }

    void prepare(const ProcessSpec& spec) override
    {
        rate_ = spec.sample_rate;
        phase_ = 0.0;
        position_ = 0;
    }

    void process(const ProcessContext& context) noexcept override
    {
        constexpr double pi = 3.14159265358979323846;
        const double increment = 2.0 * pi * 440.0 / rate_;
        const auto output = context.audio_output(output_);
        for (FrameCount i = 0; i < context.frames(); ++i) {
            const auto remaining = position_ < total_frames_ ?
                total_frames_ - position_ - 1 : 0;
            const double fade = std::min(1.0,
                static_cast<double>(std::min(position_, remaining)) /
                (0.01 * rate_));
            const auto sample = static_cast<Sample>(
                0.1 * fade * std::sin(phase_)
            );
            output(0, i) = sample;
            output(1, i) = sample;
            ++position_;
            phase_ += increment;
            if (phase_ >= 2.0 * pi) {
                phase_ -= 2.0 * pi;
            }
        }
    }

private:
    AudioOutputIndex output_;
    FrameIndex total_frames_;
    FrameIndex position_ = 0;
    double rate_ = 48000.0;
    double phase_ = 0.0;
};

}  // namespace

int main(int argc, char* argv[])
{
    using namespace grafite;
    using namespace grafite::io::alsa;
    try {
        PcmConfig config;
        bool multigraph = false;
        bool device_given = false;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg(argv[i]);
            if (arg == "--multigraph") {
                multigraph = true;
            } else if (arg == "--help") {
                std::cout << "Usage: " << argv[0]
                          << " [PCM device] [--multigraph]\n";
                return 0;
            } else if (!device_given && !arg.empty() && arg.front() != '-') {
                config.device = argv[i];
                device_given = true;
            } else {
                std::cerr << "Unexpected argument: " << arg << '\n';
                return 2;
            }
        }

        // Deliberately use a maximum DSP block below the PCM period.
        constexpr FrameCount block_size = 256;
        const FrameIndex total_frames = 3 * config.sample_rate;
        ProcessSpec spec;
        spec.sample_rate = config.sample_rate;
        spec.max_block_size = block_size;

        Graph source;
        const auto source_out = source.add_audio_output("Stereo", 2);
        auto& oscillator = source.add_node<SineNode>(total_frames);
        source.connect(oscillator, AudioOutputIndex{0}, source_out);

        std::optional<Engine> engine;
        std::optional<ExecutionDomain> domain;
        std::unique_ptr<io::AudioProcessor> processor;
        if (multigraph) {
            // Register the downstream graph first to exercise scheduling.
            Graph master;
            const auto in = master.add_audio_input("In", 2);
            const auto out = master.add_audio_output("Out", 2);
            auto& gain = master.add_node<examples::GainNode>(2, 1.0F);
            master.connect(in, gain, AudioInputIndex{0});
            master.connect(gain, AudioOutputIndex{0}, out);
            const std::array connections{
                DomainAudioConnection{{{2}, source_out}, {{1}, in}}
            };
            std::vector<CompiledGraph> additional;
            additional.push_back(std::move(source).compile(spec));
            domain.emplace(std::move(master).compile(spec),
                           std::move(additional), connections);
            processor = std::make_unique<io::DomainAudioProcessor>(
                *domain, std::vector<DomainAudioInputAddress>{},
                std::vector<DomainAudioOutputAddress>{{{1}, out}}
            );
        } else {
            engine.emplace(std::move(source).compile(spec));
            processor = std::make_unique<io::EngineAudioProcessor>(
                *engine, std::vector<GraphAudioInputId>{},
                std::vector<GraphAudioOutputId>{source_out}
            );
        }

        examples::OutputLevelProcessor measured(*processor);
        AlsaPlayback playback(config, measured, block_size, total_frames);
        std::cout << "PCM device: " << playback.config().device
                  << "\nMode: " << (multigraph ? "domain" : "engine")
                  << "\nPlaying a quiet 440 Hz DSP sine for 3 seconds..."
                  << std::endl;
        playback.start();
        playback.wait();

        const auto d = playback.diagnostics();
        const auto timeline = multigraph ? domain->frame_position() :
            engine->frame_position();
        std::cout << "Requested frames: " << d.requested_frames
                  << "\nProcessed frames: " << d.processed_frames
                  << "\nWritten frames: " << d.written_frames
                  << "\nDSP timeline frames: " << timeline
                  << "\nWrite calls: " << d.write_calls
                  << "\nPartial writes: " << d.partial_writes
                  << "\nWait timeouts: " << d.wait_timeouts
                  << "\nXRUN events: " << d.xruns
                  << "\nRecovery events: " << d.recoveries
                  << "\nPCM error: " << d.error
                  << "\nCleanup error: " << d.cleanup_error
                  << "\nDrained: " << std::boolalpha << d.drained
                  << "\nCancelled: " << d.cancelled
                  << "\nOutput level samples: " << measured.samples()
                  << "\nOutput nonfinite samples: " << measured.nonfinite()
                  << "\nOutput RMS: " << measured.rms()
                  << "\nOutput Peak: " << measured.peak() << '\n';
        if (d.error != 0) {
            std::cerr << snd_strerror(d.error) << '\n';
        }
        return d.error == 0 && d.cleanup_error == 0 && d.drained &&
               d.requested_frames == d.written_frames &&
               d.requested_frames == d.processed_frames &&
               timeline == d.processed_frames &&
               measured.nonfinite() == 0 && measured.rms() > 0.0 &&
               measured.samples() == 2 * timeline ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "ALSA Engine sine failed: " << error.what() << '\n';
        return 1;
    }
}
