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

#ifndef GRAFITE_EXAMPLE_SYNTH_TRACE_HPP
#define GRAFITE_EXAMPLE_SYNTH_TRACE_HPP

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <string>
#include <vector>

#include "grafite/event/midi_event.hpp"
#include "grafite/event/event_buffer.hpp"
#include "grafite/io/audio_processor.hpp"
#include "grafite/io/wav_writer.hpp"

namespace grafite::examples {

/// Example-only, preallocated trace. The processing thread is the sole
/// writer. File I/O and inspection take place only after playback joins.
class SynthTrace final : public io::AudioProcessor {
public:
    SynthTrace(io::AudioProcessor& inner, event::EventBufferView input,
               std::array<ConstAudioBufferView, 4> controls,
               bool mono, FrameCount capacity, bool capture)
        : inner_(inner), input_(input), controls_(controls), mono_(mono),
          audio_(capture ? capacity : 0),
          events_(capture ? 65536 : 0), blocks_(capture ? 65536 : 0),
          capture_(capture) {}

    void begin_render_batch(std::optional<io::HostTime> time) noexcept override
    {
        inner_.begin_render_batch(time);
    }

    void end_render_batch() noexcept override
    {
        inner_.end_render_batch();
    }

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        inner_.process(inputs, outputs, frames);
        if (!frames) return;
        const auto signal = outputs[0];
        double peak = 0;
        for (FrameCount i = 0; i < frames; ++i) {
            peak = std::max(peak, std::abs(double(signal(0, i))));
            if (capture_ && position_ + i < audio_.size())
                audio_[position_ + i] = signal(0, i);
        }
        if (mono_) {
            final_pitch = controls_[0](0, frames - 1);
            final_gate = controls_[1](0, frames - 1);
            final_envelope = controls_[2](0, frames - 1);
            final_idle = controls_[3](0, frames - 1);
        }
        last_peak = peak;
        if (capture_) {
            for (const auto& item : input_) {
                if (event_count_ == events_.size()) {
                    ++dropped;
                    continue;
                }
                const auto offset = item.frame_offset();
                auto& row = events_[event_count_++];
                row.frame = position_ + offset;
                row.size = event::MidiEvent::size(item);
                for (std::size_t j = 0; j < row.size && j < 3; ++j)
                    row.bytes[j] = event::MidiEvent::byte(item, j);
                if (mono_ && offset < frames)
                    for (unsigned j = 0; j < 4; ++j)
                        row.cv[j] = controls_[j](0, offset);
            }
            if (block_count_ < blocks_.size()) {
                blocks_[block_count_++] = {position_, frames, final_pitch,
                    final_gate, final_envelope, final_idle, peak};
            } else {
                ++dropped;
            }
        }
        position_ += frames;
    }

    void write(const std::string& prefix, unsigned rate) const
    {
        if (!capture_) return;
        if (position_ > audio_.size()) throw std::runtime_error("Trace audio overflow");
        io::WavWriter writer(prefix + ".wav", 1, rate);
        writer.write_frames(ConstAudioBufferView(audio_.data(), 1,
            static_cast<FrameCount>(position_),
            static_cast<FrameCount>(position_)), static_cast<FrameCount>(position_));
        writer.close();
        std::ofstream events(prefix + ".events.csv");
        std::ofstream blocks(prefix + ".blocks.csv");
        events << "frame,size,status,data1,data2,pitch_hz,gate,envelope,idle\n";
        for (std::size_t i = 0; i < event_count_; ++i) {
            const auto& e = events_[i];
            events << e.frame << ',' << e.size;
            for (auto byte : e.bytes) events << ',' << byte;
            for (auto value : e.cv) events << ',' << value;
            events << '\n';
        }
        blocks << "frame,frames,pitch_hz,gate,envelope,idle,peak\n";
        for (std::size_t i = 0; i < block_count_; ++i) {
            const auto& b = blocks_[i];
            blocks << b.frame << ',' << b.frames << ',' << b.pitch
                   << ',' << b.gate << ',' << b.envelope << ',' << b.idle
                   << ',' << b.peak << '\n';
        }
        events.close();
        blocks.close();
        if (!events || !blocks) throw std::runtime_error("Cannot write synth trace");
    }

    [[nodiscard]] bool mono_idle() const noexcept
    {
        return !mono_ || (position_ && final_gate == 0 &&
            final_envelope == 0 && final_idle == 1 && last_peak == 0);
    }

    double final_pitch = 0, final_gate = 0, final_envelope = 0;
    double final_idle = 0, last_peak = 0;
    std::uint64_t dropped = 0;

private:
    struct EventRow {
        FrameIndex frame = 0;
        std::size_t size = 0;
        std::array<unsigned, 3> bytes{};
        std::array<Sample, 4> cv{};
    };
    struct BlockRow {
        FrameIndex frame;
        FrameCount frames;
        double pitch, gate, envelope, idle, peak;
    };
    io::AudioProcessor& inner_;
    event::EventBufferView input_;
    std::array<ConstAudioBufferView, 4> controls_;
    bool mono_;
    std::vector<Sample> audio_;
    std::vector<EventRow> events_;
    std::vector<BlockRow> blocks_;
    bool capture_;
    FrameIndex position_ = 0;
    std::size_t event_count_ = 0, block_count_ = 0;
};

}  // namespace grafite::examples

#endif
