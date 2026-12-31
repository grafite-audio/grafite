// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITED_SESSION_RUNTIME_HPP
#define GRAFITED_SESSION_RUNTIME_HPP

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/io/parameter_input.hpp"
#include "grafite/io/timed_midi_input.hpp"
#include "grafite/session/builtin_catalog.hpp"
#include "grafite/session/preset.hpp"
#include "grafite/session/session_file.hpp"

namespace grafite::daemon {

/// Initial daemon operating limits, not limits of the portable library.
/// Session files are local operator-trusted input, not remotely supplied.
inline void check_session_budget(const session::SessionDefinition& d)
{
    const auto& spec = d.processing;
    if (!std::isfinite(spec.sample_rate) || spec.sample_rate < 8000 ||
        spec.sample_rate > 192000 || spec.max_block_size < 16 ||
        spec.max_block_size > 4096 || spec.max_events_per_port == 0 ||
        spec.max_events_per_port > 4096 || d.graphs.size() > 32 ||
        d.audio_inputs.size() > 32 || d.audio_outputs.size() > 32 ||
        d.event_inputs.size() > 128)
        throw std::invalid_argument("Session exceeds daemon operating limits");
    std::size_t modules = 0, ports = 0, links = 0, queue_slots = 0;
    const auto check_graph = [&](const session::GraphDefinition& g) {
        modules += g.modules.size();
        ports += g.audio_inputs.size() + g.audio_outputs.size() +
                 g.event_inputs.size() + g.event_outputs.size();
        links += g.audio_connections.size() + g.event_connections.size() +
                 g.audio_input_connections.size() + g.audio_output_connections.size() +
                 g.event_input_connections.size() + g.event_output_connections.size() +
                 g.parameters.size() + g.parameter_buses.size();
        for (const auto* group : {&g.audio_inputs, &g.audio_outputs})
            for (const auto& p : *group)
                if (p.channels == 0 || p.channels > 32)
                    throw std::invalid_argument("Session boundary channel limit");
        for (const auto& m : g.modules) {
            const auto it = m.config.find("channels");
            if (it != m.config.end()) {
                const auto* count = std::get_if<std::int64_t>(&it->second);
                if (!count || *count < 1 || *count > 32)
                    throw std::invalid_argument("Session module channel limit");
            }
        }
    };
    for (const auto& g : d.graphs) check_graph(g);
    for (const auto& item : d.composites) {
        check_graph(item.graph);
        if (item.polyphony && item.polyphony->channels > 32)
            throw std::invalid_argument("Voice channel limit");
    }
    for (const auto& queue : d.event_inputs) {
        if (queue.capacity == 0 || queue.capacity > 16384)
            throw std::invalid_argument("Session event queue limit");
        queue_slots += queue.capacity;
    }
    if (modules > 256 || ports > 256 || links > 2048 || queue_slots > 131072 ||
        d.audio_connections.size() > 256 ||
        d.delayed_audio_connections.size() > 256 - d.audio_connections.size() ||
        d.parameter_state.size() > 2048)
        throw std::invalid_argument("Session exceeds daemon topology limits");
}

/// Application-independent session resource owner. Each producer has an
/// exclusive SPSC queue; explicitly merged inputs have multiple queues.
class SessionRuntime {
    session::ModuleCatalog catalog_;

public:
    explicit SessionRuntime(const std::string& path,
                            std::map<std::string, unsigned> bindings = {},
                            std::multimap<std::string, unsigned> merged = {},
                            std::function<void(session::ModuleCatalog&)> extend = {})
        : native_bindings(std::move(bindings)), merged_bindings(std::move(merged))
    {
        session::register_builtin_provider(catalog_);
        if (extend) extend(catalog_);
        definition = session::load_session(path, catalog_.registry());
        check_session_budget(definition);
        built = session::SessionBuilder(catalog_.registry(), catalog_.contracts()).build(definition);
        // Validate all source owners and expanded capacity before opening
        // devices or allocating additional queues/adapters.
        std::set<unsigned> selected;
        const auto lookup = [&](const std::string& id) -> const session::EventQueue& {
            const auto q = std::find_if(definition.event_inputs.begin(),
                definition.event_inputs.end(), [&](const auto& item) {
                    return item.identity.id == id;
                });
            if (q == definition.event_inputs.end())
                throw std::invalid_argument("Unknown MIDI source queue: " + id);
            return *q;
        };
        const auto select = [&](unsigned index) {
            if (!selected.insert(index).second)
                throw std::invalid_argument("Duplicate native MIDI source index");
        };
        for (const auto& [id, index] : native_bindings) {
            const auto caps = built.resolved.event_input_capabilities(lookup(id).input);
            if (!caps.midi || caps.parameter)
                throw std::invalid_argument("Native MIDI requires a MIDI-only queue: " + id);
            if (merged_bindings.count(id))
                throw std::invalid_argument("Conflicting exclusive and merged MIDI binding: " + id);
            select(index);
        }
        std::size_t slots = 0;
        for (const auto& queue : definition.event_inputs) slots += queue.capacity;
        for (const auto& [id, index] : merged_bindings) {
            const auto& queue = lookup(id);
            if (!built.resolved.event_input_capabilities(queue.input).midi)
                throw std::invalid_argument("Merged MIDI requires MIDI capability: " + id);
            const auto count = merged_bindings.count(id);
            if (count >= event::ScheduledEventQueue::max_merged_sources ||
                queue.capacity > 16384 / (count + 1) ||
                queue.capacity > 131072 - slots)
                throw std::invalid_argument("Merged MIDI source capacity limit: " + id);
            slots += queue.capacity;
            select(index);
        }
        const auto lead = FrameIndex{3} * definition.processing.max_block_size;
        for (const auto& [address, descriptor] : built.resolved.parameters)
            requested.emplace(address, descriptor.default_value);
        for (const auto& p : definition.parameter_state)
            requested.at(p.address()) = p.value;

        for (const auto& queue : definition.event_inputs) {
            std::vector<ParameterDescriptor> schema;
            for (const auto& [address, descriptor] : built.resolved.parameters)
                if (std::get<0>(address) == queue.input.graph &&
                    std::get<1>(address) == queue.input.port)
                    schema.push_back(descriptor);
            auto& target = *built.runtime.event_queues.at(queue.identity.id);
            const auto capabilities =
                built.resolved.event_input_capabilities(queue.input);
            if (capabilities.parameter) {
                parameters.emplace(queue.identity.id,
                    std::make_unique<io::ParameterInput>(schema,
                        host().clock(), target, lead));
            }
            if (capabilities.midi) {
                auto adapter = std::make_unique<io::TimedMidiInput>(
                    host().clock(), target, lead);
                const auto native = native_bindings.find(queue.identity.id);
                if (native != native_bindings.end())
                    native_midi.emplace(native->second, std::move(adapter));
                else midi.emplace(queue.identity.id, std::move(adapter));
                // The service queue is registered first, followed by native
                // sources in ascending source-index order, independent of
                // CLI argument order. Each has its own timestamp watermark.
                for (const auto index : merged_indices(queue.identity.id)) {
                    auto& source = host().add_event_source(
                        built.runtime.bindings.event_input(queue.input), queue.capacity);
                    merged_queues.emplace(index, &source);
                    native_midi.emplace(index, std::make_unique<io::TimedMidiInput>(
                        host().clock(), source, lead));
                }
            }
            // Mixed service adapters share the serialized service owner.
            // Every native adapter has its own queue, even when merged.
        }
        inputs = widths(definition.audio_inputs, true);
        outputs = widths(definition.audio_outputs, false);
    }

    runtime::RuntimeHost& host() noexcept { return *built.runtime.host; }

    std::vector<unsigned> merged_indices(const std::string& id) const
    {
        std::vector<unsigned> indices;
        const auto [first, last] = merged_bindings.equal_range(id);
        for (auto it = first; it != last; ++it) indices.push_back(it->second);
        std::sort(indices.begin(), indices.end());
        return indices;
    }

    io::ParameterSubmitResult set_parameter(const session::ParameterAddress& address,
                                           double value, FrameIndex& adjustment)
    {
        const auto found = built.resolved.parameters.find(address);
        const auto* queue = built.resolved.parameter_queue(address);
        if (found == built.resolved.parameters.end() || !queue)
            return io::ParameterSubmitResult::unknown_id;
        const auto result = parameters.at(queue->name)->submit_arrival(
            io::monotonic_now(), found->second.id, value, adjustment);
        if (result == io::ParameterSubmitResult::accepted)
            requested.at(address) = value;
        return result;
    }

    // Same prepared adapter and requested-state semantics as v1.
    io::ParameterSubmitResult set_parameter_frame(
        const session::ParameterAddress& address, double value, FrameIndex frame)
    {
        const auto found = built.resolved.parameters.find(address);
        const auto* queue = built.resolved.parameter_queue(address);
        if (found == built.resolved.parameters.end() || !queue)
            return io::ParameterSubmitResult::unknown_id;
        const auto result = parameters.at(queue->name)->submit_frame(
            frame, found->second.id, value);
        if (result == io::ParameterSubmitResult::accepted)
            requested.at(address) = value;
        return result;
    }

    /// After the driver and every producer stopped; only applied targets
    /// are persisted. An unapplied request is never mistaken for a target.
    void save(const std::string& path)
    {
        auto copy = definition;
        copy.parameter_state = session::capture_applied_state(built);
        (void)session::SessionBuilder(catalog_.registry(), catalog_.contracts()).resolve(copy);
        session::save_session(path, copy);
    }

    session::SessionDefinition definition;
    session::BuiltSession built;
    std::vector<ChannelCount> inputs, outputs;
    std::map<session::ParameterAddress, double> requested;
    std::map<std::string, std::unique_ptr<io::ParameterInput>> parameters;
    std::map<std::string, std::unique_ptr<io::TimedMidiInput>> midi;
    const std::map<std::string, unsigned> native_bindings;
    const std::multimap<std::string, unsigned> merged_bindings;
    std::map<unsigned, std::atomic<bool>> native_loss;
    std::map<unsigned, std::unique_ptr<io::TimedMidiInput>> native_midi;
    std::map<unsigned, event::ScheduledEventQueue*> merged_queues;

private:
    std::vector<ChannelCount> widths(const std::vector<session::AudioBinding>& bindings,
                                     bool input) const
    {
        std::vector<ChannelCount> result;
        for (const auto& binding : bindings) {
            for (const auto& graph : definition.graphs) {
                if (graph.identity.id != binding.endpoint.graph) continue;
                const auto& ports = input ? graph.audio_inputs : graph.audio_outputs;
                for (const auto& port : ports)
                    if (port.identity.id == binding.endpoint.port)
                        result.push_back(port.channels);
            }
        }
        if (result.size() != bindings.size())
            throw std::logic_error("Unresolved session audio bus");
        return result;
    }

};

}  // namespace grafite::daemon

#endif
