// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_VOICE_INTERFACE_HPP
#define GRAFITE_SESSION_VOICE_INTERFACE_HPP

#include <array>
#include <stdexcept>
#include <string>
#include <string_view>

#include "grafite/session/module_contract.hpp"

namespace grafite::session {

/// The only supported voice interface; distinct from the outer module
/// contract. See docs/architecture/dsp.md for signal/lifecycle semantics.
inline constexpr std::string_view midi1_voice_type = "grafite.voice.midi1";
inline constexpr ContractVersion midi1_voice_version{1, 0};

inline constexpr std::array<const char*, 6> midi1_voice_inputs{
    "frequency", "gate", "velocity", "wheel", "bend", "sustain"};
inline constexpr std::array<const char*, 2> midi1_voice_outputs{
    "audio", "complete"};

/// Setup-only reference to a voice graph/allocator contract. This is
/// not a provider module, a factory registration or a plugin ABI.
struct VoiceInterface {
    std::string type{midi1_voice_type};
    ContractVersion version = midi1_voice_version;
};

inline bool is_midi1_voice(const VoiceInterface& voice) noexcept
{
    return voice.type == midi1_voice_type && voice.version == midi1_voice_version;
}

/// No older/newer compatibility or fallback is inferred for voice
/// interfaces. Future implementations must opt in explicitly.
inline void require_voice_interface(const VoiceInterface& voice)
{
    if (!is_midi1_voice(voice))
        throw std::invalid_argument("Unsupported voice interface: " +
                                    voice.type + "@" +
                                    version_string(voice.version));
}

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_VOICE_INTERFACE_HPP
