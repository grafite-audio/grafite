// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_BUILTIN_CATALOG_HPP
#define GRAFITE_SESSION_BUILTIN_CATALOG_HPP

#include "grafite/dsp/builtin_modules.hpp"
#include "grafite/session/builtin_contracts.hpp"
#include "grafite/session/module_catalog.hpp"

namespace grafite::session {

namespace detail {

struct BuiltinRegistrationSink {
    const ModuleContracts& contracts;
    std::vector<ModuleRegistration> modules;

    void register_module(ModuleDescriptor descriptor, ModuleFactory factory)
    {
        auto contract = contracts.require(descriptor.type, 1);
        modules.push_back({std::move(descriptor), std::move(factory),
                           std::move(contract)});
    }
};

}  // namespace detail

/// Register the built-in provider atomically using the existing recipes
/// and semantic contracts. The provider revision is not the package version.
inline void register_builtin_provider(ModuleCatalog& catalog)
{
    ModuleContracts contracts;
    register_builtin_contracts(contracts);
    detail::BuiltinRegistrationSink sink{contracts, {}};
    dsp::detail::register_builtin_module_recipes(sink);
    if (sink.modules.size() != contracts.size())
        throw std::logic_error("Built-in recipe/contract count mismatch");
    catalog.register_provider({"grafite", 1}, std::move(sink.modules));
}

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_BUILTIN_CATALOG_HPP
