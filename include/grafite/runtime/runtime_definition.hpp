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

#ifndef GRAFITE_RUNTIME_RUNTIME_DEFINITION_HPP
#define GRAFITE_RUNTIME_RUNTIME_DEFINITION_HPP

#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "grafite/core/domain_definition.hpp"
#include "grafite/runtime/runtime_host.hpp"

namespace grafite::runtime {

struct EventQueueDefinition {
    std::string name;
    GraphBoundaryEndpoint input;
    std::size_t capacity = 256;
};

/// Backend-independent startup configuration. Audio bus order matches
/// the order expected by the driver. Empty input/output lists are valid.
struct RuntimeDefinition {
    DomainDefinition domain;
    std::vector<GraphBoundaryEndpoint> audio_inputs, audio_outputs;
    std::vector<EventQueueDefinition> event_inputs;
};

/// The host is stationary and owns all queues. The non-owning queue
/// pointers are valid only while this host lives; do not retain them
/// across replacement/destruction or violate its SPSC ownership rules.
struct BuiltRuntime {
    std::unique_ptr<RuntimeHost> host;
    DomainBindings bindings;
    std::map<std::string, event::ScheduledEventQueue*> event_queues;
};

/// Setup-only construction. No driver, device, server or session
/// ownership. The caller still chooses and manages the RuntimeSession.
class RuntimeBuilder {
public:
    explicit RuntimeBuilder(const ModuleRegistry& registry)
        : domains_(registry) {}

    [[nodiscard]]
    BuiltRuntime build(const RuntimeDefinition& definition,
                       const ProcessSpec& spec) const
    {
        auto built = domains_.build(definition.domain, spec);
        std::vector<DomainAudioInputAddress> inputs;
        std::vector<DomainAudioOutputAddress> outputs;
        inputs.reserve(definition.audio_inputs.size());
        outputs.reserve(definition.audio_outputs.size());
        for (const auto& ep : definition.audio_inputs) {
            inputs.push_back(built.bindings.audio_input(ep));
        }
        for (const auto& ep : definition.audio_outputs) {
            outputs.push_back(built.bindings.audio_output(ep));
        }
        BuiltRuntime result{
            std::make_unique<RuntimeHost>(std::move(built.domain),
                                          inputs, outputs),
            std::move(built.bindings), {}};
        for (const auto& queue : definition.event_inputs) {
            if (queue.name.empty() || result.event_queues.count(queue.name) ||
                queue.capacity == 0) {
                throw std::invalid_argument("Invalid or duplicate event queue: " +
                                            queue.name);
            }
            auto& ingress = result.host->add_event_input(
                result.bindings.event_input(queue.input), queue.capacity);
            result.event_queues.emplace(queue.name, &ingress);
        }
        return result;
    }

private:
    DomainBuilder domains_;
};

}  // namespace grafite::runtime

#endif  // GRAFITE_RUNTIME_RUNTIME_DEFINITION_HPP
