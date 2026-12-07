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

#ifndef GRAFITED_SYNTH_RUNTIME_HPP
#define GRAFITED_SYNTH_RUNTIME_HPP

#include <array>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "grafite/runtime/runtime_definition.hpp"
#include "grafite/dsp/builtin_modules.hpp"
#include "grafite/io/timed_midi_input.hpp"
#include "grafite/io/parameter_input.hpp"
#include "../common/synthesis/application_support.hpp"
#include "options.hpp"

namespace grafite::daemon {

using namespace grafite::runtime;
using namespace grafite::io;
using namespace grafite::app::synthesis;

inline constexpr double rate = 48000;
inline constexpr FrameCount block = 512;

// A resource owns its control adapters, not its compiled graph. Graph
// storage is owned by the shared RuntimeHost. All bindings are setup-only.
class InstrumentRuntime {
public:
    InstrumentRuntime(unsigned id, const Options& o)
        : id_(id), voices_(o.voices), channel_(o.channel),
          virtual_midi_(!o.demo && (!o.midi || id != 1)),
          parameter_control_(!o.demo)
    {}

    void bind(BuiltRuntime& built, dsp::PolyphonicVoiceNode& poly,
              const std::string& name)
    {
        poly_ = &poly;
        output_ = built.bindings.audio_output({name, "Stereo"});
        if (output_.graph.value != id_)
            throw std::logic_error("Unexpected instrument graph identity");
        midi_ = built.event_queues.at(name + "/midi");
        parameters_ = built.event_queues.at(name + "/parameters");
        auto& host = *built.host;
        timed = std::make_unique<TimedMidiInput>(host.clock(), *midi_, block * 3);
        const auto schema = poly_->parameter_descriptors(dsp::PolyphonicVoiceNode::parameter_input);
        schema_.assign(schema.begin(), schema.end());
        input_ = std::make_unique<ParameterInput>(
            schema_, host.clock(), *parameters_, block * 3);
    }

    unsigned id() const noexcept { return id_; }
    unsigned voices() const noexcept { return voices_; }
    unsigned channel() const noexcept { return channel_; }
    bool virtual_midi() const noexcept { return virtual_midi_; }
    bool parameter_control() const noexcept { return parameter_control_; }
    DomainAudioOutputAddress output_address() const noexcept
    {
        return output_;
    }

    // Setup-only absolute scheduling used by deterministic tests/demo.
    void schedule_note(FrameIndex frame, unsigned note, unsigned velocity)
    {
        if (midi_->submit(frame, event::MidiEvent::make(0,
                (velocity ? 0x90 : 0x80) | (channel_ - 1), note, velocity)) !=
            event::SubmitResult::accepted)
            throw std::runtime_error("Cannot queue scheduled note");
    }

    void schedule_parameter(FrameIndex frame, ParameterId id, double target)
    {
        if (input_->submit_frame(frame, id, target) != ParameterSubmitResult::accepted)
            throw std::runtime_error("Cannot queue scheduled parameter");
    }

    void schedule_demo(unsigned channel, double gain)
    {
        const auto send = [&](FrameIndex frame, unsigned status, unsigned note,
                              unsigned velocity) {
            if (midi_->submit(frame, event::MidiEvent::make(
                    0, status | (channel - 1), note, velocity)) !=
                event::SubmitResult::accepted)
                throw std::runtime_error("Cannot queue demo MIDI");
        };
        send(0, 0x90, 60, 100);
        send(6000, 0x90, 64, 90);
        send(24000, 0x80, 60, 0);
        send(24000, 0x80, 64, 0);
        if (input_->submit_frame(12000, filter_cutoff_id, 3000) !=
                ParameterSubmitResult::accepted ||
            input_->submit_frame(18000, dsp::PolyphonicVoiceNode::master_gain_id,
                                 gain * 0.5) != ParameterSubmitResult::accepted)
            throw std::runtime_error("Cannot queue demo parameters");
    }

    const std::vector<ParameterDescriptor>& schema() const noexcept { return schema_; }
    ParameterSubmitResult set_parameter(ParameterId id, double target,
                                        FrameIndex& adjustment)
    {
        return input_->submit_arrival(monotonic_now(), id, target, adjustment);
    }
    MidiSubmitResult send_midi(std::uint8_t status, std::uint8_t a,
                               std::uint8_t b, FrameIndex& adjustment)
    {
        const std::array<std::uint8_t, 3> bytes{status, a, b};
        return timed->submit_arrival(monotonic_now(), bytes, adjustment);
    }

    const dsp::PolyphonicState& state() { return *poly_->read_state(); }
    void report_state() { report_live_state(*poly_); }
    auto midi_stats() const { return midi_->stats(); }
    auto parameter_stats() const { return parameters_->stats(); }

    std::unique_ptr<TimedMidiInput> timed;

private:
    unsigned id_, voices_, channel_;
    bool virtual_midi_, parameter_control_;
    DomainAudioOutputAddress output_{};
    dsp::PolyphonicVoiceNode* poly_ = nullptr;
    event::ScheduledEventQueue* midi_ = nullptr;
    event::ScheduledEventQueue* parameters_ = nullptr;
    std::vector<ParameterDescriptor> schema_;
    std::unique_ptr<ParameterInput> input_;
};

// Fixed instrument registry and prepared execution domain. Each instrument
// has separate MIDI/control inputs and snapshot. For N>1 a final graph
// receives the domain's deterministic fan-in and applies 1/N static gain.
class SynthRuntime {
public:
    explicit SynthRuntime(const Options& o)
    {
        if (!o.instruments || o.instruments > 4)
            throw std::invalid_argument("Invalid instrument count");
        ModuleRegistry registry;
        dsp::register_builtin_modules(registry);
        // Application-local factory: the resource key links the typed
        // snapshot consumer to the exact instance created by the builder.
        // The registry and this non-owning table exist only during setup.
        std::map<std::string, dsp::PolyphonicVoiceNode*> instances;
        registry.register_module({"grafited.subtractive_synth",
            "Subtractive synthesizer", {
                {"resource", std::string{}, {}},
                {"voices", std::int64_t{8}, {}},
                {"channel", std::int64_t{0}, {}},
                {"gain", 0.1, {}},
                {"reserve", std::int64_t{2}, {}},
                {"cc_map", std::int64_t{0}, {}}}},
            [&instances](const ModuleConfig& c) {
                const auto& name = std::get<std::string>(c.at("resource"));
                const auto voices = std::get<std::int64_t>(c.at("voices"));
                const auto channel = std::get<std::int64_t>(c.at("channel"));
                const auto reserve = std::get<std::int64_t>(c.at("reserve"));
                const auto cc = std::get<std::int64_t>(c.at("cc_map"));
                const auto gain = std::get<double>(c.at("gain"));
                if (name.empty() || instances.count(name) ||
                    voices < 1 || voices > 128 || channel < 0 ||
                    channel > 15 || reserve < 0 || reserve > 32 ||
                    cc < 0 || cc > 1) {
                    throw std::invalid_argument("Invalid synth factory configuration");
                }
                auto poly = make_polyphonic_voice(
                    static_cast<std::size_t>(voices),
                    static_cast<unsigned>(channel), gain, {},
                    dsp::Waveform::saw,
                    dsp::SvfSpec{dsp::FilterMode::lowpass, 1000, 0.707},
                    Modulation::all, 2, 0.005, dsp::VoiceMix::root_capacity,
                    0.003, dsp::VoiceOverlapSpec{
                        static_cast<std::size_t>(reserve), 0.010});
                if (cc) bind_example_cc(*poly, gain);
                poly->enable_state_publication();
                instances.emplace(name, poly.get());
                return poly;
            });

        RuntimeDefinition definition;
        const auto name_for = [](unsigned id) {
            return "instrument_" + std::to_string(id);
        };
        for (unsigned id = 1; id <= o.instruments; ++id) {
            const auto name = name_for(id);
            GraphDefinition graph;
            graph.nodes = {{"voice", "grafited.subtractive_synth", {
                {"resource", name}, {"voices", std::int64_t{o.voices}},
                {"channel", std::int64_t{o.channel - 1}},
                {"gain", o.gain}, {"reserve", std::int64_t{o.reserve}},
                {"cc_map", std::int64_t{o.cc_map ? 1 : 0}}}}};
            graph.event_inputs = {"MIDI", "Parameters"};
            graph.audio_outputs = {{"Stereo", 2}};
            graph.event_input_connections = {
                {"MIDI", {"voice", dsp::PolyphonicVoiceNode::midi_input}},
                {"Parameters", {"voice", dsp::PolyphonicVoiceNode::parameter_input}}
            };
            graph.audio_output_connections = {{{"voice", {0}}, "Stereo"}};
            graph.parameter_buses = {
                {"Parameters", {"voice", dsp::PolyphonicVoiceNode::parameter_input}}
            };
            definition.domain.graphs.push_back({name, std::move(graph)});
            definition.event_inputs.push_back({name + "/midi", {name, "MIDI"}, 4096});
            definition.event_inputs.push_back(
                {name + "/parameters", {name, "Parameters"}, 256});
            instruments_.push_back(std::make_unique<InstrumentRuntime>(id, o));
        }
        if (o.instruments > 1) {
            GraphDefinition mixer;
            mixer.nodes = {{"gain", "grafite.gain", {
                {"channels", std::int64_t{2}},
                {"initial_gain", 1.0 / o.instruments}}}};
            mixer.audio_inputs = {{"Sum", 2}};
            mixer.audio_outputs = {{"Stereo", 2}};
            mixer.audio_input_connections = {{"Sum", {"gain", {0}}}};
            mixer.audio_output_connections = {{{"gain", {0}}, "Stereo"}};
            definition.domain.graphs.push_back({"mixer", std::move(mixer)});
            for (unsigned id = 1; id <= o.instruments; ++id) {
                definition.domain.audio_connections.push_back(
                    {{name_for(id), "Stereo"}, {"mixer", "Sum"}});
            }
            definition.audio_outputs = {{"mixer", "Stereo"}};
        } else {
            definition.audio_outputs = {{name_for(1), "Stereo"}};
        }
        auto built = RuntimeBuilder(registry).build(definition, {rate, block, 256});
        for (auto& instrument : instruments_) {
            const auto name = name_for(instrument->id());
            instrument->bind(built, *instances.at(name), name);
        }
        host = std::move(built.host);
    }

    std::size_t count() const noexcept { return instruments_.size(); }
    InstrumentRuntime& instrument(unsigned id)
    {
        if (!id || id > count()) throw std::invalid_argument("Unknown instrument");
        return *instruments_[id - 1];
    }
    void report_state()
    {
        for (const auto& instrument : instruments_) {
            if (count() > 1) std::cout << "instrument=" << instrument->id() << ' ';
            instrument->report_state();
        }
    }

    event::EventDrainStats midi_stats() const { return aggregate(true); }
    event::EventDrainStats parameter_stats() const { return aggregate(false); }

    // Declared first so instrument adapters are destroyed before host.
    std::unique_ptr<RuntimeHost> host;

private:
    event::EventDrainStats aggregate(bool midi) const
    {
        event::EventDrainStats result{};
        for (const auto& instrument : instruments_) {
            const auto stats = midi ? instrument->midi_stats() : instrument->parameter_stats();
            result.delivered += stats.delivered;
            result.late += stats.late;
            result.dropped += stats.dropped;
        }
        return result;
    }

    std::vector<std::unique_ptr<InstrumentRuntime>> instruments_;
};

}  // namespace grafite::daemon

#endif  // GRAFITED_SYNTH_RUNTIME_HPP
