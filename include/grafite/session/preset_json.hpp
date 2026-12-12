// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_PRESET_JSON_HPP
#define GRAFITE_SESSION_PRESET_JSON_HPP

#include "grafite/session/preset.hpp"
#include "grafite/session/session_json.hpp"

namespace grafite::session {

[[nodiscard]] std::string serialize_preset(
    const PresetDefinition& preset, JsonStyle style = JsonStyle::readable);

[[nodiscard]] PresetDefinition deserialize_preset(std::string_view text);

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_PRESET_JSON_HPP
