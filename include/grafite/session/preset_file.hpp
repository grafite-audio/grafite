// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_PRESET_FILE_HPP
#define GRAFITE_SESSION_PRESET_FILE_HPP

#include "grafite/session/preset_json.hpp"
#include "grafite/session/session_file.hpp"

namespace grafite::session {

[[nodiscard]] inline PresetDefinition load_preset(const std::filesystem::path& path)
{
    return detail::load_document(path,
        [](std::string_view text) { return deserialize_preset(text); });
}

inline void save_preset(const std::filesystem::path& path,
                        const PresetDefinition& preset,
                        JsonStyle style = JsonStyle::readable)
{
    detail::save_document(path, [&] { return serialize_preset(preset, style); });
}

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_PRESET_FILE_HPP
