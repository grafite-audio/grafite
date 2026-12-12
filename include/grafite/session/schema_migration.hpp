// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_SCHEMA_MIGRATION_HPP
#define GRAFITE_SESSION_SCHEMA_MIGRATION_HPP

#include "grafite/session/preset_json.hpp"

namespace grafite::session {

/// Explicit schema-1 session/preset conversion. No graph creation, no
/// default materialization, no mutation of the input. The registry-free
/// overload validates option lexical variants; use the descriptor-aware
/// overload for files containing registry-specific number spellings.
[[nodiscard]] std::string migrate_schema1(
    std::string_view text, JsonStyle style = JsonStyle::readable);

[[nodiscard]] std::string migrate_schema1(
    std::string_view text, const ModuleRegistry& registry,
    JsonStyle style = JsonStyle::readable);

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_SCHEMA_MIGRATION_HPP
