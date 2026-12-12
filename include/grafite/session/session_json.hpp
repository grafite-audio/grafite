// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_SESSION_JSON_HPP
#define GRAFITE_SESSION_SESSION_JSON_HPP

#include <string>
#include <string_view>

#include "grafite/session/json_format.hpp"
#include "grafite/session/session_definition.hpp"

namespace grafite::session {

/// Deterministic UTF-8 JSON, preserving array/declaration order and exact
/// configuration variant types. Structural serialization only; use
/// SessionBuilder to validate graph semantics. Setup/control side only.
[[nodiscard]] std::string serialize_session(
    const SessionDefinition& definition, JsonStyle style = JsonStyle::readable);

/// Registry-independent structural decoding. Integer spelling maps to
/// int64, decimal/exponent spelling to double, and strings to strings.
/// No factory or runtime creation. Unknown fields/versions reject.
[[nodiscard]] SessionDefinition deserialize_session(std::string_view text);

/// Preferred for editable session files. Resolve constructor option types
/// from the registry, including exact numeric cross-type conversion.
/// Unknown modules/options reject; graph semantics and contract versions
/// still require SessionBuilder. The C++ ModuleRegistry API remains strict.
[[nodiscard]] SessionDefinition deserialize_session(
    std::string_view text, const ModuleRegistry& registry);

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_SESSION_JSON_HPP
