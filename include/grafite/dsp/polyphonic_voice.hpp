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

#ifndef GRAFITE_DSP_POLYPHONIC_VOICE_HPP
#define GRAFITE_DSP_POLYPHONIC_VOICE_HPP

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <functional>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/core/graph.hpp"
#include "grafite/dsp/voice_allocator.hpp"
#include "grafite/event/midi_event.hpp"

namespace grafite::dsp {

/// Fixed voice boundary, all control inputs mono. The author connects
/// only the controls needed by the voice. Both outputs must be connected.
/// Completion must stay positive and audio silent after release completion
/// until the next reset; a zero audio sample alone does not mean complete.
struct VoiceGraphPorts {
    GraphAudioInputId frequency, gate, velocity, wheel, bend, sustain;
    GraphAudioOutputId audio, complete;
};

/// A MIDI-controlled instrument composed from independently prepared graphs.
/// Factory runs only in prepare(), once per slot, and must build a voice
/// with the supplied boundary (no additional external ports). Children must
/// explicitly support real-time reset and arbitrary nonzero subblocks.
/// Each assignment resets the entire child (including parameter defaults).
/// One MIDI channel; no shared mutable state between instances.
/// Constant gain = master_gain / capacity, independent of active count.
/// A hard steal can click. No output clipping or normalization.
class PolyphonicVoiceNode final : public Node {
public:
    using VoiceFactory = std::function<void(Graph&, const VoiceGraphPorts&)>;

    explicit PolyphonicVoiceNode(VoiceFactory factory, std::size_t capacity = 8,
        ChannelCount channels = 2, unsigned channel = 0,
        double master_gain = 0.1, double bend_range = 2)
        : factory_(std::move(factory)), allocator_(capacity),
          channels_(channels), channel_(channel),
          gain_(master_gain / static_cast<double>(capacity)),
          bend_range_(bend_range)
    {
        if (!factory_ || !channels || channel > 15 ||
            !std::isfinite(master_gain) || master_gain < 0 ||
            master_gain > 1 || !std::isfinite(bend_range) ||
            bend_range < 0 || bend_range > 24) {
            throw std::invalid_argument("Invalid polyphonic voice configuration");
        }
        (void)add_event_input();
        (void)add_audio_output(channels);
        for (std::size_t n = 0; n < frequency_.size(); ++n) {
            frequency_[n] = static_cast<Sample>(
                440.0 * std::exp2((static_cast<double>(n) - 69) / 12));
        }
    }

    /// Rebuild off the processing thread; failure preserves old prepared state.
    void prepare(const ProcessSpec& spec) override
    {
        std::vector<std::unique_ptr<Prepared>> next;
        next.reserve(allocator_.size());
        for (std::size_t i = 0; i < allocator_.size(); ++i) {
            Graph graph;
            const VoiceGraphPorts ports{
                graph.add_audio_input("Frequency", 1),
                graph.add_audio_input("Gate", 1),
                graph.add_audio_input("Velocity", 1),
                graph.add_audio_input("Wheel", 1),
                graph.add_audio_input("Bend", 1),
                graph.add_audio_input("Sustain", 1),
                graph.add_audio_output("Audio", channels_),
                graph.add_audio_output("Complete", 1)
            };
            factory_(graph, ports);
            if (graph.audio_ports().size() != 8 || !graph.event_ports().empty()) {
                throw std::invalid_argument("Unexpected voice boundary");
            }
            const auto connected = [&](GraphAudioOutputId id) {
                const auto& connections = graph.audio_output_connections();
                return std::any_of(connections.begin(), connections.end(),
                    [&](const auto& c) { return c.destination.value == id.value; });
            };
            if (!connected(ports.audio) || !connected(ports.complete)) {
                throw std::invalid_argument("Voice outputs must be connected");
            }
            auto child = std::move(graph).compile(spec);
            if (!child.supports_realtime_reset()) {
                throw std::invalid_argument("Voice does not support RT reset");
            }
            next.push_back(std::make_unique<Prepared>(std::move(child), ports));
        }
        pool_.swap(next);
        reset();
    }

    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override
    {
        return pool_.size() == allocator_.size();
    }

    void reset() noexcept override
    {
        for (auto& slot : pool_) slot->graph.reset();
        allocator_.reset();
        wheel_ = bend_ = 0;
        bend_ratio_ = 1;
    }

    /// Inspection only by the processing owner or while stopped.
    [[nodiscard]] const VoiceAllocator& allocator() const noexcept
    {
        return allocator_;
    }

    void process(const ProcessContext& context) noexcept override
    {
        if (!context.frames()) return;
        assert(pool_.size() == allocator_.size());
        auto output = context.audio_output(AudioOutputIndex{0});
        for (ChannelCount ch = 0; ch < channels_; ++ch) {
            std::fill_n(output.channel(ch), context.frames(), Sample{0});
        }
        const auto events = context.event_input(EventInputIndex{0});
        FrameCount start = 0;
        std::size_t cursor = 0;
        while (start < context.frames()) {
            // Ordered events; consume all equal offsets before rendering.
            while (cursor < events.size() &&
                   events[cursor].frame_offset() <= start) {
                if (events[cursor].frame_offset() == start) apply(events[cursor]);
                ++cursor;
            }
            const auto end = cursor < events.size()
                ? std::min(context.frames(), events[cursor].frame_offset())
                : context.frames();
            render(output, start, end - start, context.frame_position());
            start = end;
        }
    }

private:
    struct Prepared {
        Prepared(CompiledGraph child, const VoiceGraphPorts& p)
            : graph(std::move(child)),
              inputs{graph.audio_input_buffer(p.frequency),
                     graph.audio_input_buffer(p.gate),
                     graph.audio_input_buffer(p.velocity),
                     graph.audio_input_buffer(p.wheel),
                     graph.audio_input_buffer(p.bend),
                     graph.audio_input_buffer(p.sustain)},
              audio(graph.audio_output_buffer(p.audio)),
              complete(graph.audio_output_buffer(p.complete))
        {}
        CompiledGraph graph;
        std::array<AudioBufferView, 6> inputs;
        ConstAudioBufferView audio, complete;
    };

    void render(AudioBufferView output, FrameCount start, FrameCount frames,
                FrameIndex position) noexcept
    {
        for (std::size_t i = 0; i < pool_.size(); ++i) {
            const auto& v = allocator_.voice(i);
            if (v.phase == VoicePhase::idle) continue;
            auto& slot = *pool_[i];
            if (allocator_.take_reset(i)) slot.graph.reset();
            const std::array<Sample, 6> values{
                static_cast<Sample>(frequency_[v.note] * bend_ratio_),
                v.phase == VoicePhase::active ? 1.0F : 0.0F,
                static_cast<Sample>(v.velocity) / 127.0F,
                wheel_, bend_, allocator_.sustain() ? 1.0F : 0.0F
            };
            for (std::size_t k = 0; k < values.size(); ++k) {
                std::fill_n(slot.inputs[k].channel(0), frames, values[k]);
            }
            slot.graph.process(frames, position + start);
            for (ChannelCount ch = 0; ch < channels_; ++ch) {
                for (FrameCount j = 0; j < frames; ++j) {
                    output(ch, start + j) +=
                        static_cast<Sample>(slot.audio(ch, j) * gain_);
                }
            }
            if (v.phase == VoicePhase::releasing &&
                slot.complete(0, frames - 1) > 0) {
                allocator_.complete_release(i);
            }
        }
    }

    void set_bend(unsigned value) noexcept
    {
        const int centered = static_cast<int>(value) - 8192;
        bend_ = static_cast<Sample>(
            centered / (centered < 0 ? 8192.0 : 8191.0));
        bend_ratio_ = std::exp2(bend_range_ * bend_ / 12.0);
    }

    void control(unsigned cc, unsigned value) noexcept
    {
        switch (cc) {
        case 1: wheel_ = static_cast<Sample>(value) / 127.0F; break;
        case 64: allocator_.set_sustain(value >= 64); break;
        case 120:
            for (auto& slot : pool_) slot->graph.reset();
            allocator_.all_sound_off();
            break;
        case 121:
            wheel_ = 0;
            set_bend(8192);
            allocator_.set_sustain(false);
            break;
        case 123: allocator_.all_notes_off(); break;
        default: break;
        }
    }

    void apply(const event::Event& e) noexcept
    {
        using event::MidiEvent;
        if (MidiEvent::size(e) != 3) return;
        const auto status = MidiEvent::byte(e, 0);
        const auto a = MidiEvent::byte(e, 1);
        const auto b = MidiEvent::byte(e, 2);
        if ((status & 0x0f) != channel_ || a >= 128 || b >= 128) return;
        switch (status & 0xf0) {
        case 0x80: allocator_.note_off(a); break;
        case 0x90:
            if (b) (void)allocator_.note_on(a, b);
            else allocator_.note_off(a);
            break;
        case 0xb0: control(a, b); break;
        case 0xe0: set_bend(static_cast<unsigned>(a) |
                     (static_cast<unsigned>(b) << 7)); break;
        default: break;
        }
    }

    VoiceFactory factory_;
    VoiceAllocator allocator_;
    const ChannelCount channels_;
    const unsigned channel_;
    const double gain_, bend_range_;
    std::array<Sample, 128> frequency_{};
    std::vector<std::unique_ptr<Prepared>> pool_;
    Sample wheel_ = 0, bend_ = 0;
    double bend_ratio_ = 1;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_POLYPHONIC_VOICE_HPP
