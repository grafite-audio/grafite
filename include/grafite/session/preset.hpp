// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_PRESET_HPP
#define GRAFITE_SESSION_PRESET_HPP

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "grafite/session/session_definition.hpp"

namespace grafite::session {

inline constexpr std::uint32_t current_preset_version = 2;

/// Graph-local persistent parameter plus the semantic receiver contract.
/// Graph identity is intentionally absent: apply to a compatible graph
/// selected by the caller, not an absolute runtime ID.
struct PresetValue {
    std::string input, parameter, module, port, type;
    ContractVersion contract_version{};
    std::string unit;
    double value = 0;
};

struct PresetDefinition {
    std::uint32_t schema_version = current_preset_version;
    Identity identity;
    std::vector<PresetValue> parameters;
};

/// Structural validation independent of registry or runtime.
inline void validate_preset(const PresetDefinition& preset)
{
    if (preset.schema_version != current_preset_version)
        throw std::invalid_argument("Unsupported preset schema version");
    require_key(preset.identity.id, "preset");
    if (preset.parameters.empty())
        throw std::invalid_argument("Empty preset");
    std::set<std::pair<std::string, std::string>> seen;
    for (const auto& value : preset.parameters) {
        require_key(value.input, "preset input");
        require_key(value.parameter, "preset parameter");
        require_key(value.module, "preset module");
        require_key(value.port, "preset port");
        require_key(value.type, "preset type");
        if (!value.contract_version || !std::isfinite(value.value))
            throw std::invalid_argument("Invalid preset parameter");
        if (!seen.emplace(value.input, value.parameter).second)
            throw std::invalid_argument("Duplicate preset parameter");
    }
}

/// Read actual applied targets after stopping all processing/producers.
/// Only queue-bound exposed parameters can be restored by this model.
/// Unsupported inspection fails rather than guessing from defaults or
/// pending requests. An optional graph selects a smaller capture scope.
inline std::vector<ParameterValue> capture_applied_state(
    const BuiltSession& built, const std::optional<std::string>& graph = {})
{
    const auto& host = *built.runtime.host;
    if (host.running()) throw std::logic_error("Cannot capture running runtime");
    if (graph) (void)built.runtime.bindings.graph(*graph);
    std::vector<ParameterValue> state;
    for (const auto& [address, descriptor] : built.resolved.parameters) {
        const auto& [graph_id, input, key] = address;
        if ((graph && *graph != graph_id) ||
            !built.resolved.parameter_queue(address)) continue;
        const auto& binding = built.resolved.parameter_bindings.at(address);
        const auto& g = built.runtime.bindings.graph(graph_id);
        const auto value = host.stopped_parameter_target(
            g.id, g.ports.nodes.at(binding.module), binding.event_input,
            descriptor.id);
        if (!value || !descriptor.accepts(*value))
            throw std::invalid_argument("Applied target unavailable: " +
                                        graph_id + "/" + input + "/" + key);
        state.push_back({graph_id, input, key, *value});
    }
    return state;
}

/// Construct a graph-local preset from explicitly supplied coherent
/// targets. Values can come from an applied snapshot or a controller's
/// requested state; the caller owns the provenance. No live DSP reads.
inline PresetDefinition make_preset(
    const ResolvedSession& resolved, const std::string& graph,
    Identity identity, const std::vector<ParameterValue>& values)
{
    PresetDefinition preset;
    preset.identity = std::move(identity);
    for (const auto& value : values) {
        if (value.graph != graph) continue;
        const auto address = value.address();
        const auto& descriptor = resolved.parameter(address);
        const auto& binding = resolved.parameter_bindings.at(address);
        if (!resolved.parameter_queue(address) || !descriptor.accepts(value.value))
            throw std::invalid_argument("Unrestorable preset parameter: " +
                                        value.parameter);
        preset.parameters.push_back({value.input, value.parameter,
            binding.module, binding.port, binding.type, binding.contract_version,
            descriptor.unit, value.value});
    }
    validate_preset(preset);
    std::sort(preset.parameters.begin(), preset.parameters.end(),
        [](const auto& a, const auto& b) {
            return std::tie(a.input, a.parameter) < std::tie(b.input, b.parameter);
        });
    return preset;
}

inline PresetDefinition capture_applied_preset(
    const BuiltSession& built, const std::string& graph, Identity identity)
{
    return make_preset(built.resolved, graph, std::move(identity),
                       capture_applied_state(built, graph));
}

/// Overlay a sparse preset on a copy of the definition. All entries
/// must match the selected graph's symbolic receiver, contract version,
/// physical unit and current range. A preset cannot require a newer
/// contract than the target definition, and the actual provider must
/// explicitly support the preset's version. Omitted entries are unchanged.
/// Validation and mutation occur only on a private candidate; the
/// supplied definition and any running host remain untouched.
/// Build a fresh host with the returned configuration to recall it.
inline SessionDefinition with_preset(
    const SessionDefinition& definition, const SessionBuilder& builder,
    const std::string& graph, const PresetDefinition& preset)
{
    validate_preset(preset);
    const auto resolved = builder.resolve(definition);
    auto candidate = definition;
    for (const auto& value : preset.parameters) {
        const ParameterAddress address{graph, value.input, value.parameter};
        const auto& descriptor = resolved.parameter(address);
        const auto& binding = resolved.parameter_bindings.at(address);
        if (!resolved.parameter_queue(address) ||
            binding.module != value.module || binding.port != value.port ||
            binding.type != value.type ||
            !supports_contract(binding.contract_version, std::uint32_t{0},
                               value.contract_version) ||
            !supports_contract(binding.provided_contract_version,
                               binding.compatible_since_minor,
                               value.contract_version) ||
            descriptor.unit != value.unit || !descriptor.accepts(value.value))
            throw std::invalid_argument("Incompatible preset parameter: " +
                                        value.input + "/" + value.parameter);
        const auto found = std::find_if(candidate.parameter_state.begin(),
            candidate.parameter_state.end(),
            [&](const auto& p) { return p.address() == address; });
        if (found == candidate.parameter_state.end())
            candidate.parameter_state.push_back(
                {graph, value.input, value.parameter, value.value});
        else found->value = value.value;
    }
    (void)builder.resolve(candidate); // capacity and entire state validation
    return candidate;
}

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_PRESET_HPP
