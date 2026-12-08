// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_MODULE_CATALOG_HPP
#define GRAFITE_SESSION_MODULE_CATALOG_HPP

#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "grafite/session/module_contract.hpp"

namespace grafite::session {

/// Provider revision is independent of each module's semantic contract.
struct ProviderIdentity {
    std::string id;
    std::uint32_t version = 1;
};

struct ModuleRegistration {
    ModuleDescriptor descriptor;
    ModuleFactory factory;
    ModuleContract contract;
};

/// Setup-only owner of coordinated, source-linked module registrations.
/// No concurrent registration/readers, unload, replacement or global
/// state. Factories are owned by value and must own their dependencies;
/// constructed nodes must not borrow temporary registration state.
/// A successful registration invalidates borrowed catalog references
/// (including SessionBuilder); reacquire them before further use.
class ModuleCatalog {
    struct State {
        std::map<std::string, ProviderIdentity> providers;
        std::map<std::string, std::string> owners;
        ModuleRegistry registry;
        ModuleContracts contracts;
    };

public:
    ModuleCatalog() = default;
    ModuleCatalog(const ModuleCatalog&) = delete;
    ModuleCatalog& operator=(const ModuleCatalog&) = delete;

    const ModuleRegistry& registry() const noexcept { return state_->registry; }
    const ModuleContracts& contracts() const noexcept { return state_->contracts; }

    const ProviderIdentity* find_provider(const std::string& id) const noexcept
    {
        const auto it = state_->providers.find(id);
        return it == state_->providers.end() ? nullptr : &it->second;
    }

    const ProviderIdentity* provider_for(const std::string& type) const noexcept
    {
        const auto it = state_->owners.find(type);
        return it == state_->owners.end() ? nullptr : find_provider(it->second);
    }

    /// Register all of a provider's recipes, or none. Default instances
    /// are probed before publication; configured instances are still
    /// validated by ModuleContracts::resolve at session build time.
    /// This does not certify factory purity or real-time safety.
    void register_provider(ProviderIdentity provider,
                           std::vector<ModuleRegistration> modules)
    {
        require_key(provider.id, "provider");
        if (!provider.version || modules.empty() || find_provider(provider.id))
            throw std::invalid_argument("Invalid or duplicate provider: " +
                                        provider.id);

        auto candidate = std::make_unique<State>(*state_);
        const auto prefix = provider.id + ".";
        for (auto& module : modules) {
            const auto type = module.descriptor.type;
            require_key(type, "module type");
            if (!type.starts_with(prefix) || type.size() == prefix.size() ||
                type != module.contract.type)
                throw std::invalid_argument("Provider/module identity mismatch: " +
                                            type);
            const auto version = module.contract.version;
            candidate->registry.register_module(std::move(module.descriptor),
                                                std::move(module.factory));
            candidate->contracts.add(std::move(module.contract));
            (void)candidate->contracts.resolve(candidate->registry, type,
                                               version, {});
            candidate->owners.emplace(type, provider.id);
        }
        const auto id = provider.id;
        candidate->providers.emplace(id, std::move(provider));
        state_.swap(candidate);
    }

private:
    std::unique_ptr<State> state_ = std::make_unique<State>();
};

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_MODULE_CATALOG_HPP
