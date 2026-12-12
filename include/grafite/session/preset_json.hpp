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

namespace detail {

template<> struct Codec<PresetValue> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("input", v.input);
        a("parameter", v.parameter);
        if constexpr (std::is_same_v<A, ObjectWriter>) {
            a("receiver", Endpoint{v.module, v.port});
        } else {
            Endpoint receiver;
            a("receiver", receiver);
            v.module = std::move(receiver.module);
            v.port = std::move(receiver.port);
        }
        a("type", v.type);
        a("contract_version", v.contract_version);
        a("unit", v.unit);
        a("value", v.value);
    }
};

template<> struct Codec<PresetDefinition> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a.literal("format", "grafite.preset");
        a("schema_version", v.schema_version);
        Codec<Identity>::fields(a, v.identity);
        a("parameters", v.parameters);
    }
};

inline void check_preset(const PresetDefinition& preset)
{
    try {
        validate_preset(preset);
    } catch (const std::invalid_argument& e) {
        throw SessionFormatError(e.what());
    }
}

}  // namespace detail

[[nodiscard]] inline std::string serialize_preset(
    const PresetDefinition& preset, JsonStyle style = JsonStyle::readable)
{
    detail::check_preset(preset);
    return detail::Writer(style == JsonStyle::readable).write(
        detail::encode(preset));
}

[[nodiscard]] inline PresetDefinition deserialize_preset(std::string_view text)
{
    const auto json = detail::Parser(text).parse();
    const auto& object = detail::as<detail::Json::Object>(json, "preset object");
    if (detail::as<std::string>(detail::member(object, "format"), "format") !=
        "grafite.preset") throw SessionFormatError("unexpected preset format");
    if (detail::integral<std::uint32_t>(detail::member(object, "schema_version")) !=
        current_preset_version)
        throw SessionFormatError("unsupported preset schema version");
    auto preset = detail::decode<PresetDefinition>(json);
    detail::check_preset(preset);
    return preset;
}

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_PRESET_JSON_HPP
