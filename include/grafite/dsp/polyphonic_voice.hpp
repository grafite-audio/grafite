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
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/control/latest_snapshot.hpp"
#include "grafite/control/midi_cc_map.hpp"
#include "grafite/control/parameter_smoother.hpp"
#include "grafite/core/graph.hpp"
#include "grafite/dsp/polyphonic_state.hpp"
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
    // One event input per declared parameter bus, in declaration order.
    std::vector<GraphEventInputId> parameters;
};

/// Public instrument descriptor and receiver-local parameter ID.
/// A bus can fan out to compatible receivers with identical local schema.
struct VoiceParameterRoute {
    ParameterDescriptor parameter;
    ParameterId child_id;
};

struct VoiceParameterBus {
    std::string name;
    std::vector<VoiceParameterRoute> routes;
};

enum class VoiceMix { capacity, root_capacity, unity };

/// Optional physical graph reserve for bounded waveform-preserving steals.
/// Zero reserve retains the sample-blend/hard-steal behavior.
struct VoiceOverlapSpec {
    std::size_t reserve_voices = 0;
    double release_seconds = 0.010;
};

inline double voice_mix_divisor(VoiceMix mix, std::size_t capacity)
{
    switch (mix) {
    case VoiceMix::capacity: return static_cast<double>(capacity);
    case VoiceMix::root_capacity: return std::sqrt(static_cast<double>(capacity));
    case VoiceMix::unity: return 1;
    }
    throw std::invalid_argument("Invalid voice mixing policy");
}

/// A MIDI-controlled instrument composed from independently prepared graphs.
/// Factory runs only in prepare(), once per slot, and must build a voice
/// with the supplied boundary (no additional external ports). Children must
/// explicitly support real-time reset and arbitrary nonzero subblocks.
/// Each assignment resets the entire child, then restores shared values.
/// The separate control port accepts sample-accurate ParameterEvents.
/// One MIDI channel; no shared mutable state between instances.
/// Static voice normalization; never depends on active voice count.
/// Optional master gain smoothing advances once per output frame.
/// Optional bounded waveform overlap using a preallocated graph reserve,
/// with last-sample blend fallback. No clipping or automatic normalization.
class PolyphonicVoiceNode final : public Node {
public:
    using VoiceFactory = std::function<void(Graph&, const VoiceGraphPorts&)>;
    static constexpr std::size_t max_reserve_voices = 32;
    static constexpr ParameterId master_gain_id{1};
    static constexpr EventInputIndex midi_input{0}, parameter_input{1};

    explicit PolyphonicVoiceNode(VoiceFactory factory, std::size_t capacity = 8,
        ChannelCount channels = 2, unsigned channel = 0,
        double master_gain = 0.1, double bend_range = 2,
        std::vector<VoiceParameterBus> buses = {},
        double smoothing_seconds = 0, VoiceMix mix = VoiceMix::capacity,
        double steal_seconds = 0, VoiceOverlapSpec overlap = {})
        : factory_(std::move(factory)), allocator_(capacity),
          channels_(channels), channel_(channel),
          bend_range_(bend_range), buses_(std::move(buses)),
          parameters_(descriptors(master_gain, buses_)),
          master_(smoothing_seconds), divisor_(voice_mix_divisor(mix, capacity)),
          initialize_parameters_(parameters_.descriptors().size(), false),
          steal_seconds_(steal_seconds), overlap_(overlap)
    {
        if (!factory_ || !channels || channel > 15 ||
            !std::isfinite(master_gain) || master_gain < 0 ||
            master_gain > 1 || !std::isfinite(bend_range) ||
            bend_range < 0 || bend_range > 24 ||
            !std::isfinite(steal_seconds) || steal_seconds < 0 ||
            steal_seconds > 0.1 || overlap.reserve_voices > max_reserve_voices ||
            !std::isfinite(overlap.release_seconds) || overlap.release_seconds <= 0 ||
            overlap.release_seconds > 0.1 || (overlap.reserve_voices && !steal_seconds)) {
            throw std::invalid_argument("Invalid polyphonic voice configuration");
        }
        (void)add_event_input(); // MIDI
        (void)add_event_input(); // shared parameters
        (void)add_audio_output(channels);
        for (std::size_t n = 0; n < frequency_.size(); ++n) {
            frequency_[n] = static_cast<Sample>(
                440.0 * std::exp2((static_cast<double>(n) - 69) / 12));
        }
    }

    /// Setup only before prepare. Mapped CC uses the same authoritative
    /// parameter update path as the external parameter input.
    void bind_midi_cc(MidiCcBinding binding)
    {
        if (!pool_.empty()) throw std::logic_error("Bind MIDI CC before prepare");
        cc_map_.bind(binding, parameters_.descriptors());
    }

    /// Setup only, before prepare and before consumer/producer start.
    /// The mailbox remains at a stable address across stopped reprepare.
    /// Descriptors are immutable; the consumer may inspect them separately.
    void enable_state_publication()
    {
        if (state_) return;
        if (!pool_.empty())
            throw std::logic_error("Enable state publication before prepare");
        PolyphonicState initial;
        initial.parameters.resize(parameters_.descriptors().size());
        for (std::size_t i = 0; i < initial.parameters.size(); ++i) {
            initial.parameters[i] = {parameters_.descriptors()[i].id,
                                     parameters_.value(i)};
        }
        initial.master_gain_effective = parameters_.value(0);
        initial.voices.resize(allocator_.size());
        initial.tails.resize(overlap_.reserve_voices);
        for (std::size_t i = 0; i < initial.voices.size(); ++i)
            initial.voices[i].graph_id = i;
        for (std::size_t i = 0; i < initial.tails.size(); ++i)
            initial.tails[i].graph_id = allocator_.size() + i;
        state_ = std::make_unique<LatestSnapshot<PolyphonicState>>(initial);
    }

    /// Single consumer only. Null when publication is disabled.
    /// Copy on the consumer side if retaining data across another read.
    /// The node and mailbox must outlive the reader; stop it before teardown.
    [[nodiscard]] const PolyphonicState* read_state() noexcept
    {
        return state_ ? &state_->read() : nullptr;
    }

    /// Rebuild off the processing thread; failure preserves old prepared state.
    void prepare(const ProcessSpec& spec) override
    {
        auto next_master = master_;
        next_master.prepare(spec.sample_rate);
        const double count = std::ceil(steal_seconds_ * spec.sample_rate);
        if (!std::isfinite(count) || count >= static_cast<double>(
                std::numeric_limits<FrameCount>::max())) {
            throw std::invalid_argument("Invalid steal transition length");
        }
        const auto next_length = steal_seconds_ > 0
            ? std::max(FrameCount{2}, static_cast<FrameCount>(count)) : 0;
        const double overlap_count = std::ceil(overlap_.release_seconds * spec.sample_rate);
        if (overlap_.reserve_voices && (!std::isfinite(overlap_count) ||
            overlap_count >= static_cast<double>(std::numeric_limits<FrameCount>::max()))) {
            throw std::invalid_argument("Invalid overlap transition length");
        }
        const auto next_overlap_length = overlap_.reserve_voices
            ? std::max(FrameCount{2}, static_cast<FrameCount>(overlap_count)) : 0;
        std::vector<double> next_gains(spec.max_block_size);
        std::vector<std::unique_ptr<Prepared>> next;
        next.reserve(allocator_.size());
        std::vector<std::unique_ptr<Prepared>> next_reserve;
        next_reserve.reserve(overlap_.reserve_voices);
        for (std::size_t i = 0; i < allocator_.size() + overlap_.reserve_voices; ++i) {
            Graph graph;
            VoiceGraphPorts ports{
                graph.add_audio_input("Frequency", 1),
                graph.add_audio_input("Gate", 1),
                graph.add_audio_input("Velocity", 1),
                graph.add_audio_input("Wheel", 1),
                graph.add_audio_input("Bend", 1),
                graph.add_audio_input("Sustain", 1),
                graph.add_audio_output("Audio", channels_),
                graph.add_audio_output("Complete", 1), {}
            };
            for (const auto& bus : buses_) {
                if (bus.routes.size() > spec.max_events_per_port) {
                    throw std::invalid_argument("Voice parameter replay exceeds capacity");
                }
                ports.parameters.push_back(graph.add_event_input(bus.name));
            }
            factory_(graph, ports);
            if (graph.audio_ports().size() != 8 ||
                graph.event_ports().size() != buses_.size()) {
                throw std::invalid_argument("Unexpected voice boundary");
            }
            validate_routes(graph, ports);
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
            auto prepared = std::make_unique<Prepared>(std::move(child), ports,
                                                        channels_, next_length != 0);
            prepared->graph_id = i;
            if (i < allocator_.size()) next.push_back(std::move(prepared));
            else next_reserve.push_back(std::move(prepared));
        }
        pool_.swap(next);
        reserve_.swap(next_reserve);
        overlap_length_ = next_overlap_length;
        gains_.swap(next_gains);
        steal_length_ = next_length;
        master_.prepare(spec.sample_rate);
        reset();
    }

    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override
    {
        return pool_.size() == allocator_.size() &&
               reserve_.size() == overlap_.reserve_voices;
    }

    void reset() noexcept override
    {
        for (auto& slot : pool_) {
            slot->graph.reset();
            slot->dirty = slot->initialize = true;
            slot->clear_transition();
        }
        clear_reserve();
        steal_transitions_ = overlap_transitions_ = overlap_fallbacks_ = 0;
        mapped_cc_ = 0;
        peak_tails_ = 0;
        parameters_.reset();
        master_.reset(parameters_.value(0));
        std::fill(initialize_parameters_.begin(), initialize_parameters_.end(), false);
        allocator_.reset();
        wheel_ = bend_ = 0;
        bend_ratio_ = 1;
        if (state_ && supports_realtime_reset()) publish_state(0, true);
    }

    [[nodiscard]] event::InputCapabilities event_input_capabilities(
        EventInputIndex index
    ) const noexcept override
    {
        auto result = Node::event_input_capabilities(index);
        result.midi = index.value == midi_input.value;
        return result;
    }

    [[nodiscard]]
    std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index
    ) const noexcept override
    {
        return index.value == parameter_input.value ? parameters_.descriptors()
            : std::span<const ParameterDescriptor>{};
    }

    [[nodiscard]] std::optional<double> parameter_target(
        EventInputIndex index, ParameterId id) const noexcept override
    {
        return index.value == parameter_input.value ? parameters_.target(id) : std::nullopt;
    }

    /// Inspection by the processing owner or while stopped, not a UI snapshot.
    [[nodiscard]]
    double parameter_value(std::size_t index) const noexcept
    {
        return parameters_.value(index);
    }

    /// Inspection only by the processing owner or while stopped.
    [[nodiscard]] const VoiceAllocator& allocator() const noexcept
    {
        return allocator_;
    }

    /// Inspection only by the processing owner or while stopped.
    [[nodiscard]] std::uint64_t steal_transitions() const noexcept
    {
        return steal_transitions_;
    }

    [[nodiscard]] std::uint64_t mapped_cc() const noexcept { return mapped_cc_; }

    [[nodiscard]] std::size_t reserve_capacity() const noexcept
    {
        return overlap_.reserve_voices;
    }

    [[nodiscard]] std::uint64_t overlap_transitions() const noexcept
    {
        return overlap_transitions_;
    }

    [[nodiscard]] std::uint64_t overlap_fallbacks() const noexcept
    {
        return overlap_fallbacks_;
    }

    [[nodiscard]] std::size_t active_tails() const noexcept
    {
        std::size_t count = 0;
        for (const auto& tail : reserve_)
            if (tail->tail_remaining) ++count;
        return count;
    }

    [[nodiscard]] std::size_t peak_tails() const noexcept { return peak_tails_; }

    [[nodiscard]] std::size_t pending_transitions() const noexcept
    {
        std::size_t count = 0;
        for (const auto& slot : pool_)
            if (slot->remaining || slot->attack_remaining || slot->transition_pending)
                ++count;
        return count + active_tails();
    }

    /// Prepared processing owner only, at a block boundary. Unlike MIDI
    /// CC120, emergency silence also clears sustain. Shared parameter
    /// targets, modulation settings and accumulated statistics survive.
    [[nodiscard]] bool supports_emergency_all_sound_off() const noexcept override
    {
        return supports_realtime_reset();
    }

    void emergency_all_sound_off() noexcept override
    {
        all_sound_off();
        allocator_.set_sustain(false);
    }

    void process(const ProcessContext& context) noexcept override
    {
        if (!context.frames()) return;
        assert(pool_.size() == allocator_.size());
        auto output = context.audio_output(AudioOutputIndex{0});
        for (ChannelCount ch = 0; ch < channels_; ++ch) {
            std::fill_n(output.channel(ch), context.frames(), Sample{0});
        }
        const auto events = context.event_input(midi_input);
        const auto controls = context.event_input_count() > 1
            ? context.event_input(parameter_input) : event::ConstEventBufferView{};
        FrameCount start = 0;
        std::size_t cursor = 0, control_cursor = 0;
        while (start < context.frames()) {
            // Ordered events; consume all equal offsets before rendering.
            while (cursor < events.size() &&
                   events[cursor].frame_offset() <= start) {
                if (events[cursor].frame_offset() == start) apply(events[cursor]);
                ++cursor;
            }
            // Independent streams: MIDI first, then parameter updates;
            // both are applied before rendering the sample.
            while (control_cursor < controls.size() &&
                   controls[control_cursor].frame_offset() <= start) {
                if (controls[control_cursor].frame_offset() == start) {
                    apply_parameter(controls[control_cursor]);
                }
                ++control_cursor;
            }
            auto end = cursor < events.size()
                ? std::min(context.frames(), events[cursor].frame_offset())
                : context.frames();
            if (control_cursor < controls.size()) {
                end = std::min(end, controls[control_cursor].frame_offset());
            }
            render(output, start, end - start, context.frame_position());
            start = end;
        }
        if (state_) publish_state(context.frame_position() + context.frames(), false);
    }

private:
    static std::vector<ParameterDescriptor> descriptors(
        double master, const std::vector<VoiceParameterBus>& buses)
    {
        std::vector<ParameterDescriptor> result{
            {master_gain_id, "master_gain", "Master gain", "ratio", 0, 1, master}
        };
        for (const auto& bus : buses) {
            if (bus.name.empty() || bus.routes.empty()) {
                throw std::invalid_argument("Empty voice parameter bus");
            }
            for (std::size_t i = 0; i < bus.routes.size(); ++i) {
                const auto& route = bus.routes[i];
                if (!route.child_id.value) {
                    throw std::invalid_argument("Invalid voice parameter target");
                }
                for (std::size_t j = 0; j < i; ++j) {
                    if (bus.routes[j].child_id == route.child_id) {
                        throw std::invalid_argument("Duplicate voice target ID");
                    }
                }
                result.push_back(route.parameter);
            }
        }
        return result;
    }

    // Validate every direct receiver off-thread. Require the declared
    // target ID, range compatibility and identical defaults.
    void validate_routes(const Graph& graph, const VoiceGraphPorts& ports) const
    {
        for (std::size_t i = 0; i < buses_.size(); ++i) {
            bool connected = false;
            for (const auto& c : graph.event_input_connections()) {
                if (c.source.value != ports.parameters[i].value) continue;
                connected = true;
                const auto* node = graph.node(c.destination.node_id);
                std::size_t index = 0;
                while (node && node->has_port(EventInputIndex{index}) &&
                       node->port_id(EventInputIndex{index}) != c.destination.port_id) {
                    ++index;
                }
                if (!node || !node->has_port(EventInputIndex{index})) {
                    throw std::invalid_argument("Invalid voice parameter receiver");
                }
                const auto schema = node->parameter_descriptors(EventInputIndex{index});
                for (const auto& route : buses_[i].routes) {
                    const auto& d = route.parameter;
                    const auto target = std::find_if(schema.begin(), schema.end(),
                        [&](const auto& x) { return x.id == route.child_id; });
                    if (target == schema.end() || target->unit != d.unit ||
                        d.minimum < target->minimum || d.maximum > target->maximum ||
                        d.default_value != target->default_value ||
                        d.choices != target->choices) {
                        throw std::invalid_argument("Incompatible voice parameter schema");
                    }
                }
            }
            if (!connected) throw std::invalid_argument("Unconnected voice parameter bus");
        }
    }

    struct Prepared {
        Prepared(CompiledGraph child, const VoiceGraphPorts& p,
                 ChannelCount channels, bool transition_enabled)
            : graph(std::move(child)),
              inputs{graph.audio_input_buffer(p.frequency),
                     graph.audio_input_buffer(p.gate),
                     graph.audio_input_buffer(p.velocity),
                     graph.audio_input_buffer(p.wheel),
                     graph.audio_input_buffer(p.bend),
                     graph.audio_input_buffer(p.sustain)},
              audio(graph.audio_output_buffer(p.audio)),
              complete(graph.audio_output_buffer(p.complete)),
              last(transition_enabled ? channels : 0),
              anchor(transition_enabled ? channels : 0)
        {
            for (auto id : p.parameters) {
                controls.push_back(graph.event_input_buffer(id));
            }
        }
        CompiledGraph graph;
        std::array<AudioBufferView, 6> inputs;
        ConstAudioBufferView audio, complete;
        std::vector<event::EventBufferView> controls;
        bool dirty = true, initialize = true;
        std::vector<Sample> last, anchor;
        FrameCount remaining = 0;
        bool history = false, transition_pending = false, graph_history = false;
        std::array<Sample, 6> last_controls{};
        std::size_t graph_id = 0;
        std::uint8_t last_note = 0, last_velocity = 0;
        FrameCount attack_remaining = 0, tail_remaining = 0;
        double last_attack_gain = 1;

        void clear_transition() noexcept
        {
            std::fill(last.begin(), last.end(), Sample{0});
            std::fill(anchor.begin(), anchor.end(), Sample{0});
            remaining = 0;
            history = transition_pending = graph_history = false;
            attack_remaining = tail_remaining = 0;
            last_attack_gain = 1;
        }
    };

    void publish_state(FrameIndex frame_end, bool is_reset) noexcept
    {
        auto& snapshot = state_->write_buffer();
        snapshot.sequence = ++state_sequence_;
        snapshot.frame_end = frame_end;
        snapshot.reset = is_reset;
        snapshot.sustain = allocator_.sustain();
        snapshot.wheel = wheel_;
        snapshot.bend = bend_;
        snapshot.master_gain_effective = master_.current();
        snapshot.allocation = allocator_.stats();
        snapshot.stolen_debt = allocator_.pending_stolen_notes();
        snapshot.mapped_cc = mapped_cc_;
        snapshot.sample_blends = steal_transitions_;
        snapshot.overlaps = overlap_transitions_;
        snapshot.overlap_fallbacks = overlap_fallbacks_;
        snapshot.peak_tails = peak_tails_;
        snapshot.active_tails = active_tails();
        snapshot.pending_transitions = pending_transitions();
        for (std::size_t i = 0; i < snapshot.parameters.size(); ++i)
            snapshot.parameters[i].target = parameters_.value(i);
        for (std::size_t i = 0; i < pool_.size(); ++i) {
            const auto& v = allocator_.voice(i);
            const auto& slot = *pool_[i];
            snapshot.voices[i] = {v.phase, v.note, v.velocity, v.pressed,
                slot.graph_id, slot.remaining, slot.attack_remaining};
        }
        for (std::size_t i = 0; i < reserve_.size(); ++i) {
            const auto& tail = *reserve_[i];
            auto& out = snapshot.tails[i];
            out = {tail.graph_id, tail.tail_remaining, 0, 0, 0};
            if (tail.tail_remaining) {
                out.note = tail.last_note;
                out.velocity = tail.last_velocity;
                out.frequency = tail.last_controls[0];
            }
        }
        state_->publish();
    }

    void clear_reserve() noexcept
    {
        for (auto& tail : reserve_) {
            tail->graph.reset();
            tail->dirty = tail->initialize = true;
            tail->clear_transition();
        }
    }

    // Swap graph ownership; the old graph continues with its last sampled
    // controls and patch, including any internal smoothing already in flight.
    // The old gate is frozen: the external fade bounds the release even for
    // a child with zero or very long ADSR release.
    bool start_overlap(std::size_t index) noexcept
    {
        auto& outgoing = *pool_[index];
        if (!outgoing.graph_history || outgoing.remaining) return false;
        for (auto& free : reserve_) {
            if (free->tail_remaining) continue;
            outgoing.tail_remaining = overlap_length_;
            outgoing.transition_pending = false;
            pool_[index].swap(free);
            auto& incoming = *pool_[index];
            incoming.clear_transition();
            incoming.attack_remaining = overlap_length_;
            ++overlap_transitions_;
            peak_tails_ = std::max(peak_tails_, active_tails());
            return true;
        }
        return false;
    }

    void begin_assignment(std::size_t index) noexcept
    {
        if (pool_[index]->transition_pending) {
            if (reserve_.empty() || !start_overlap(index)) {
                auto& slot = *pool_[index];
                std::copy(slot.last.begin(), slot.last.end(), slot.anchor.begin());
                slot.remaining = steal_length_;
                slot.attack_remaining = 0;
                slot.last_attack_gain = 1;
                slot.transition_pending = false;
                ++steal_transitions_;
                if (!reserve_.empty()) ++overlap_fallbacks_;
            }
        }
        auto& slot = *pool_[index];
        slot.graph.reset();
        slot.graph_history = false;
        slot.dirty = slot.initialize = true;
    }

    void render_tails(AudioBufferView output, FrameCount start,
                      FrameCount frames, FrameIndex position) noexcept
    {
        for (auto& tail : reserve_) {
            if (!tail->tail_remaining) continue;
            const auto count = std::min(frames, tail->tail_remaining);
            for (std::size_t k = 0; k < tail->last_controls.size(); ++k) {
                std::fill_n(tail->inputs[k].channel(0), count,
                            tail->last_controls[k]);
            }
            tail->graph.process(count, position + start);
            for (ChannelCount ch = 0; ch < channels_; ++ch) {
                for (FrameCount j = 0; j < count; ++j) {
                    const double w = static_cast<double>(tail->tail_remaining - j - 1) /
                                     static_cast<double>(overlap_length_ - 1);
                    output(ch, start + j) += static_cast<Sample>(
                        tail->audio(ch, j) * tail->last_attack_gain * w * gains_[j]);
                }
            }
            tail->tail_remaining -= count;
            if (!tail->tail_remaining) tail->clear_transition();
        }
    }

    void apply_parameter(const event::Event& e) noexcept
    {
        if (parameters_.apply(e) != ParameterUpdate::applied) return;
        const auto change = event::ParameterEvent::decode(e);
        if (change && change->id == master_gain_id) {
            if (change->initialize) master_.reset(parameters_.value(0));
        } else if (change) {
            const auto schema = parameters_.descriptors();
            for (std::size_t i = 1; i < schema.size(); ++i) {
                if (schema[i].id == change->id) {
                    initialize_parameters_[i] = change->initialize;
                    break;
                }
            }
            for (auto& slot : pool_) slot->dirty = true;
        }
    }

    void replay(Prepared& slot) noexcept
    {
        std::size_t index = 1; // master gain belongs to the pool
        for (std::size_t i = 0; i < buses_.size(); ++i) {
            auto& target = slot.controls[i];
            target.clear();
            for (const auto& route : buses_[i].routes) {
                const auto value = parameters_.value(index);
                const bool initialize = slot.initialize || initialize_parameters_[index];
                ++index;
                const bool ok = target.push(initialize
                    ? event::ParameterEvent::make_initial(0, route.child_id, value)
                    : event::ParameterEvent::make(0, route.child_id, value));
                assert(ok); (void)ok; // capacity verified in prepare
            }
        }
        slot.dirty = slot.initialize = false;
    }

    // Blend in the unscaled voice domain. The common master gain remains
    // authoritative for both the anchor and the incoming voice.
    void mix_slot(Prepared& slot, AudioBufferView output, FrameCount start,
                  FrameCount frames, bool has_audio) noexcept
    {
        const auto fade = std::min(frames, slot.remaining);
        const auto attack = has_audio ? std::min(frames, slot.attack_remaining) : 0;
        for (ChannelCount ch = 0; ch < channels_; ++ch) {
            for (FrameCount j = 0; j < fade; ++j) {
                const double w = static_cast<double>(slot.remaining - j - 1) /
                                 static_cast<double>(steal_length_ - 1);
                const double incoming = has_audio ? slot.audio(ch, j) : 0;
                const auto sample = static_cast<Sample>(
                    w * slot.anchor[ch] + (1 - w) * incoming);
                output(ch, start + j) +=
                    static_cast<Sample>(sample * gains_[j]);
                slot.last[ch] = sample;
            }
            if (has_audio) {
                // Sample-blend and overlap attack are mutually exclusive.
                for (FrameCount j = 0; j < attack; ++j) {
                    const double w = 1 - static_cast<double>(slot.attack_remaining - j - 1) /
                                         static_cast<double>(overlap_length_ - 1);
                    const auto sample = static_cast<Sample>(slot.audio(ch, j) * w);
                    output(ch, start + j) += static_cast<Sample>(sample * gains_[j]);
                    slot.last[ch] = sample;
                }
                for (FrameCount j = std::max(fade, attack); j < frames; ++j) {
                    output(ch, start + j) +=
                        static_cast<Sample>(slot.audio(ch, j) * gains_[j]);
                }
                if (steal_length_ && std::max(fade, attack) < frames)
                    slot.last[ch] = slot.audio(ch, frames - 1);
            } else if (fade < frames) {
                slot.last[ch] = 0;
            }
        }
        slot.remaining -= fade;
        slot.attack_remaining -= attack;
        if (attack) {
            slot.last_attack_gain = 1 - static_cast<double>(slot.attack_remaining) /
                                         static_cast<double>(overlap_length_ - 1);
        }
        slot.history = steal_length_ && (has_audio || slot.remaining);
    }

    void render(AudioBufferView output, FrameCount start, FrameCount frames,
                FrameIndex position) noexcept
    {
        master_.set_target(parameters_.value(0));
        for (FrameCount j = 0; j < frames; ++j) {
            gains_[j] = master_.next() / divisor_;
        }
        for (std::size_t i = 0; i < pool_.size(); ++i) {
            const auto& v = allocator_.voice(i);
            if (v.phase == VoicePhase::idle) {
                auto& slot = *pool_[i];
                if (slot.remaining) mix_slot(slot, output, start, frames, false);
                continue;
            }
            if (allocator_.take_reset(i)) begin_assignment(i);
            auto& slot = *pool_[i];
            const bool replayed = slot.dirty;
            if (replayed) replay(slot);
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
            slot.last_controls = values;
            slot.last_note = v.note;
            slot.last_velocity = v.velocity;
            slot.graph_history = true;
            if (replayed) {
                for (auto& target : slot.controls) target.clear();
            }
            mix_slot(slot, output, start, frames, true);
            if (v.phase == VoicePhase::releasing &&
                slot.complete(0, frames - 1) > 0) {
                allocator_.complete_release(i);
                slot.graph_history = false;
                slot.attack_remaining = 0;
                if (!slot.remaining) slot.clear_transition();
            }
        }
        render_tails(output, start, frames, position);
        std::fill(initialize_parameters_.begin(), initialize_parameters_.end(), false);
    }

    void set_bend(unsigned value) noexcept
    {
        const int centered = static_cast<int>(value) - 8192;
        bend_ = static_cast<Sample>(
            centered / (centered < 0 ? 8192.0 : 8191.0));
        bend_ratio_ = std::exp2(bend_range_ * bend_ / 12.0);
    }

    void all_sound_off() noexcept
    {
        for (auto& slot : pool_) {
            slot->graph.reset();
            slot->dirty = slot->initialize = true;
            slot->clear_transition();
        }
        clear_reserve();
        allocator_.all_sound_off();
    }

    void control(FrameCount offset, unsigned cc, unsigned value) noexcept
    {
        switch (cc) {
        case 1: wheel_ = static_cast<Sample>(value) / 127.0F; break;
        case 64: allocator_.set_sustain(value >= 64); break;
        case 120: all_sound_off(); break;
        case 121:
            wheel_ = 0;
            set_bend(8192);
            allocator_.set_sustain(false);
            break;
        case 123: allocator_.all_notes_off(); break;
        default:
            if (const auto mapped = cc_map_.translate(offset, cc, value)) {
                apply_parameter(*mapped);
                ++mapped_cc_;
            }
            break;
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
            if (b) {
                const auto index = allocator_.note_on(a, b);
                if (index && steal_length_) {
                    auto& slot = *pool_[*index];
                    // History is cleared on ordinary release completion.
                    // Multiple same-offset steals do not invent a sample.
                    if (slot.history) slot.transition_pending = true;
                }
            } else allocator_.note_off(a);
            break;
        case 0xb0: control(e.frame_offset(), a, b); break;
        case 0xe0: set_bend(static_cast<unsigned>(a) |
                     (static_cast<unsigned>(b) << 7)); break;
        default: break;
        }
    }

    VoiceFactory factory_;
    VoiceAllocator allocator_;
    const ChannelCount channels_;
    const unsigned channel_;
    const double bend_range_;
    const std::vector<VoiceParameterBus> buses_;
    ParameterBank parameters_;
    MidiCcMap cc_map_;
    std::uint64_t mapped_cc_ = 0;
    ParameterSmoother master_;
    const double divisor_;
    std::vector<bool> initialize_parameters_;
    std::vector<double> gains_;
    const double steal_seconds_;
    const VoiceOverlapSpec overlap_;
    FrameCount steal_length_ = 0, overlap_length_ = 0;
    std::uint64_t steal_transitions_ = 0, overlap_transitions_ = 0,
                  overlap_fallbacks_ = 0;
    std::size_t peak_tails_ = 0;
    std::array<Sample, 128> frequency_{};
    std::vector<std::unique_ptr<Prepared>> pool_, reserve_;
    Sample wheel_ = 0, bend_ = 0;
    double bend_ratio_ = 1;
    std::unique_ptr<LatestSnapshot<PolyphonicState>> state_;
    std::uint64_t state_sequence_ = 0;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_POLYPHONIC_VOICE_HPP
