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

#ifndef GRAFITE_CORE_MODULE_REGISTRY_HPP
#define GRAFITE_CORE_MODULE_REGISTRY_HPP

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "grafite/core/node.hpp"

namespace grafite {

/// Setup-time constructor values, not real-time ParameterEvent values.
/// Exact types are required; there are no implicit numeric conversions.
using ModuleValue = std::variant<std::int64_t, double, std::string>;
using ModuleConfig = std::map<std::string, ModuleValue>;

struct ModuleOption {
    std::string key;
    ModuleValue default_value;
    // Nonempty only for enumerated strings.
    std::vector<std::string> choices;
};

struct ModuleDescriptor {
    std::string type;
    std::string label;
    std::vector<ModuleOption> options;
};

/// The factory receives a complete, type-checked configuration.
using ModuleFactory =
    std::function<std::unique_ptr<Node>(const ModuleConfig&)>;

/// Structural metadata from a configured node, not duplicated in the
/// factory registry. Parameter IDs remain local to each event input.
struct ModulePortDescriptor {
    Port port;
    std::vector<ParameterDescriptor> parameters;
    event::InputCapabilities event_capabilities{};
};

/// Explicit, application-owned registry. No global mutable singleton,
/// implicit registration, plugin loading, or real-time access.
/// Registration, inspection and construction occur on the setup side.
class ModuleRegistry {
public:
    void register_module(ModuleDescriptor descriptor, ModuleFactory factory)
    {
        if (descriptor.type.empty() || descriptor.label.empty() || !factory ||
            entries_.find(descriptor.type) != entries_.end()) {
            throw std::invalid_argument("Invalid or duplicate module type");
        }
        ModuleConfig defaults;
        for (const auto& option : descriptor.options) {
            if (option.key.empty() ||
                !defaults.emplace(option.key, option.default_value).second ||
                !accepts(option, option.default_value)) {
                throw std::invalid_argument("Invalid module option");
            }
        }
        const auto key = descriptor.type;
        entries_.emplace(key, Entry{std::move(descriptor), std::move(factory)});
    }

    [[nodiscard]]
    const ModuleDescriptor* find(const std::string& type) const noexcept
    {
        const auto it = entries_.find(type);
        return it == entries_.end() ? nullptr : &it->second.descriptor;
    }

    /// Metadata copies in deterministic lexical type order.
    [[nodiscard]]
    std::vector<ModuleDescriptor> descriptors() const
    {
        std::vector<ModuleDescriptor> result;
        result.reserve(entries_.size());
        for (const auto& pair : entries_) {
            result.push_back(pair.second.descriptor);
        }
        return result;
    }

    /// Resolve defaults and validate option names/types/finite values.
    /// Node constructors remain authoritative for semantic ranges and
    /// combinations, including configuration-dependent constraints.
    [[nodiscard]]
    ModuleConfig resolve(const std::string& type,
                         const ModuleConfig& supplied = {}) const
    {
        const auto& descriptor = require(type).descriptor;
        ModuleConfig config;
        for (const auto& option : descriptor.options) {
            const auto it = supplied.find(option.key);
            const auto& value = it == supplied.end()
                ? option.default_value : it->second;
            if (!accepts(option, value)) {
                throw std::invalid_argument("Invalid module option: " +
                                            option.key);
            }
            config.emplace(option.key, value);
        }
        for (const auto& pair : supplied) {
            if (config.find(pair.first) == config.end()) {
                throw std::invalid_argument("Unknown module option: " +
                                            pair.first);
            }
        }
        return config;
    }

    [[nodiscard]]
    std::unique_ptr<Node> create(const std::string& type,
                                 const ModuleConfig& supplied = {}) const
    {
        const auto& entry = require(type);
        auto node = entry.factory(resolve(type, supplied));
        if (!node || node->id() != invalid_node_id) {
            throw std::invalid_argument("Factory must return a fresh node");
        }
        return node;
    }

    /// Inspect an instance before preparation/processing. Copies avoid
    /// exposing references tied to the lifetime of a temporary node.
    [[nodiscard]]
    static std::vector<ModulePortDescriptor> describe(const Node& node)
    {
        std::vector<ModulePortDescriptor> result;
        std::size_t event_input = 0;
        result.reserve(node.ports().size());
        for (const auto& port : node.ports()) {
            ModulePortDescriptor item{port, {}};
            if (port.is_event() && port.is_input()) {
                const auto index = EventInputIndex{event_input++};
                item.event_capabilities = node.event_input_capabilities(index);
                const auto parameters = node.parameter_descriptors(index);
                if (item.event_capabilities.parameter != !parameters.empty())
                    throw std::invalid_argument(
                        "Event capability disagrees with parameter schema");
                for (const auto& parameter : parameters) {
                    item.parameters.push_back(parameter);
                }
            }
            result.push_back(std::move(item));
        }
        return result;
    }

    [[nodiscard]]
    std::vector<ModulePortDescriptor> inspect(
        const std::string& type, const ModuleConfig& supplied = {}) const
    {
        return describe(*create(type, supplied));
    }

private:
    struct Entry {
        ModuleDescriptor descriptor;
        ModuleFactory factory;
    };

    static bool accepts(const ModuleOption& option, const ModuleValue& value)
    {
        if (option.default_value.index() != value.index()) return false;
        if (const auto* number = std::get_if<double>(&value)) {
            if (!std::isfinite(*number)) return false;
        }
        if (!option.choices.empty()) {
            const auto* name = std::get_if<std::string>(&value);
            return name && std::find(option.choices.begin(),
                option.choices.end(), *name) != option.choices.end();
        }
        return true;
    }

    const Entry& require(const std::string& type) const
    {
        const auto it = entries_.find(type);
        if (it == entries_.end()) {
            throw std::invalid_argument("Unknown module type: " + type);
        }
        return it->second;
    }

    std::map<std::string, Entry> entries_;
};

}  // namespace grafite

#endif  // GRAFITE_CORE_MODULE_REGISTRY_HPP
