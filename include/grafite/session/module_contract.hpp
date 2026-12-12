// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
//
// A modular C++ framework for real-time and offline audio/DSP processing.
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_MODULE_CONTRACT_HPP
#define GRAFITE_SESSION_MODULE_CONTRACT_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "grafite/core/module_registry.hpp"

namespace grafite::session {

/// Case-sensitive machine keys, distinct from editable display labels.
/// Local namespaces are explicit; no paths, whitespace or numeric IDs.
inline bool valid_key(std::string_view key) noexcept
{
    const auto letter = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    };
    if (key.empty() || key.size() > 128 ||
        !(letter(key.front()) || key.front() == '_')) return false;
    for (char c : key)
        if (!(letter(c) || (c >= '0' && c <= '9') ||
              c == '_' || c == '-' || c == '.')) return false;
    return true;
}

inline void require_key(std::string_view key, std::string_view context)
{
    if (!valid_key(key))
        throw std::invalid_argument(std::string(context) +
                                    ": invalid key '" + std::string(key) + "'");
}

/// The order of these groups is internal, not part of a file format.
enum class PortKind { audio_input, audio_output, event_input, event_output };

/// A semantic contract version, independent of provider and file revisions.
/// The one-argument constructor preserves source compatibility during the
/// schema-1 transition: legacy integer N denotes N.0.
struct ContractVersion {
    std::uint32_t major = 1;
    std::uint32_t minor = 0;

    constexpr ContractVersion() noexcept = default;
    constexpr ContractVersion(std::uint32_t maj, std::uint32_t min = 0) noexcept
        : major(maj), minor(min) {}

    constexpr explicit operator bool() const noexcept { return major != 0; }
    constexpr bool operator==(const ContractVersion&) const noexcept = default;
};

inline std::string version_string(ContractVersion version)
{
    return std::to_string(version.major) + "." + std::to_string(version.minor);
}

/// Numeric ordering alone is insufficient. The provider explicitly promises
/// compatibility with every minor in the inclusive supported range.
inline constexpr bool supports_contract(
    ContractVersion provided, std::optional<std::uint32_t> compatible_since_minor,
    ContractVersion required) noexcept
{
    return provided.major != 0 && required.major == provided.major &&
        required.minor <= provided.minor &&
        required.minor >= compatible_since_minor.value_or(provided.minor);
}

/// Versioned semantic names in the order of the node's typed local indices.
/// A module provider must bump the version for incompatible changes,
/// including constructor defaults and parameter keys/units/semantics.
/// One current contract per registered module type in this first model.
struct ModuleContract {
    std::string type;
    ContractVersion version{};
    std::vector<std::string> audio_inputs, audio_outputs;
    std::vector<std::string> event_inputs, event_outputs;
    // Absent: exact only. Older minors require an explicit provider promise.
    std::optional<std::uint32_t> compatible_since_minor = std::nullopt;

    const std::vector<std::string>& ports(PortKind kind) const
    {
        switch (kind) {
        case PortKind::audio_input: return audio_inputs;
        case PortKind::audio_output: return audio_outputs;
        case PortKind::event_input: return event_inputs;
        case PortKind::event_output: return event_outputs;
        }
        throw std::invalid_argument("Invalid port kind");
    }
};

inline PortKind port_kind(const Port& port) noexcept
{
    return port.is_audio()
        ? (port.is_input() ? PortKind::audio_input : PortKind::audio_output)
        : (port.is_input() ? PortKind::event_input : PortKind::event_output);
}

/// Result of setup-time inspection of a configured module. The numeric
/// indices and parameter descriptors are build-side metadata, never
/// fields of the persistent session definition.
struct ResolvedModule {
    ModuleConfig config;
    std::array<std::map<std::string, std::size_t>, 4> ports;
    std::map<std::string, std::map<std::string, ParameterDescriptor>> parameters;
    // Derived from the configured node, not repeated in ModuleContract.
    std::map<std::string, event::InputCapabilities> event_inputs;
    ContractVersion provided_version{};
    std::optional<std::uint32_t> compatible_since_minor = std::nullopt;

    std::size_t index(PortKind kind, const std::string& key) const
    {
        const auto& group = ports.at(static_cast<std::size_t>(kind));
        const auto found = group.find(key);
        if (found == group.end())
            throw std::invalid_argument("Unknown or wrong-kind port: " + key);
        return found->second;
    }

    const ParameterDescriptor& parameter(const std::string& port,
                                          const std::string& key) const
    {
        (void)index(PortKind::event_input, port);
        const auto input = parameters.find(port);
        if (input != parameters.end()) {
            const auto found = input->second.find(key);
            if (found != input->second.end()) return found->second;
        }
        throw std::invalid_argument("Unknown parameter: " + port + "/" + key);
    }
};

/// Application-owned companion to ModuleRegistry. No global registry,
/// implicit registration or real-time inspection. Providers must return
/// consistent fresh instances for identical configurations.
class ModuleContracts {
public:
    std::size_t size() const noexcept { return entries_.size(); }

    void add(ModuleContract contract)
    {
        require_key(contract.type, "module type");
        if (!contract.version || entries_.count(contract.type) ||
            (contract.compatible_since_minor &&
             *contract.compatible_since_minor > contract.version.minor))
            throw std::invalid_argument("Invalid or duplicate module contract: " +
                                        contract.type);
        for (auto kind : kinds()) {
            std::set<std::string> names;
            for (const auto& name : contract.ports(kind)) {
                require_key(name, "module port");
                if (!names.insert(name).second)
                    throw std::invalid_argument("Duplicate module port: " + name);
            }
        }
        const auto type = contract.type;
        entries_.emplace(type, std::move(contract));
    }

    const ModuleContract& require(const std::string& type,
                                  ContractVersion version) const
    {
        const auto found = entries_.find(type);
        if (found == entries_.end())
            throw std::invalid_argument("Missing module contract: " + type);
        if (!supports_contract(found->second.version,
                               found->second.compatible_since_minor, version))
            throw std::invalid_argument("Unsupported module contract version: " +
                                        type + "@" + version_string(version));
        return found->second;
    }

    /// Check the entire port layout, not merely endpoints currently used.
    /// Channel counts are configuration-dependent and validated by Graph.
    /// Parameter keys must be unambiguous within each event input.
    ResolvedModule resolve(const ModuleRegistry& registry,
                           const std::string& type, ContractVersion version,
                           const ModuleConfig& config) const
    {
        const auto& contract = require(type, version);
        ResolvedModule result;
        result.provided_version = contract.version;
        result.compatible_since_minor = contract.compatible_since_minor;
        result.config = registry.resolve(type, config);
        const auto actual = registry.inspect(type, result.config);
        std::array<std::size_t, 4> counts{};
        for (const auto& item : actual) {
            const auto kind = port_kind(item.port);
            const auto group = static_cast<std::size_t>(kind);
            const auto index = counts[group]++;
            const auto& names = contract.ports(kind);
            if (index >= names.size())
                throw std::invalid_argument("Module contract port count mismatch: " +
                                            type);
            const auto& name = names[index];
            result.ports[group].emplace(name, index);
            if (kind == PortKind::event_input) {
                result.event_inputs.emplace(name, item.event_capabilities);
                auto& parameters = result.parameters[name];
                std::set<std::uint32_t> ids;
                for (const auto& descriptor : item.parameters) {
                    validate_parameter_descriptor(descriptor);
                    require_key(descriptor.key, "parameter");
                    if (!ids.insert(descriptor.id.value).second ||
                        !parameters.emplace(descriptor.key, descriptor).second)
                        throw std::invalid_argument("Ambiguous module parameter: " +
                                                    type + "/" + name);
                }
            }
        }
        for (auto kind : kinds()) {
            if (counts[static_cast<std::size_t>(kind)] !=
                contract.ports(kind).size())
                throw std::invalid_argument("Module contract port count mismatch: " +
                                            type);
        }
        return result;
    }

private:
    static constexpr std::array<PortKind, 4> kinds() noexcept
    {
        return {PortKind::audio_input, PortKind::audio_output,
                PortKind::event_input, PortKind::event_output};
    }

    std::map<std::string, ModuleContract> entries_;
};

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_MODULE_CONTRACT_HPP
