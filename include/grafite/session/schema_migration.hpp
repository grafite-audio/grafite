// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_SCHEMA_MIGRATION_HPP
#define GRAFITE_SESSION_SCHEMA_MIGRATION_HPP

#include <initializer_list>

#include "grafite/session/preset_json.hpp"

namespace grafite::session {

namespace detail::migration {

inline Json& required(Json::Object& object, const char* key)
{
    const auto it = object.find(key);
    if (it == object.end())
        throw SessionFormatError(std::string("missing schema-1 field: ") + key);
    return it->second;
}

inline Json::Object& object(Json& value)
{
    auto* out = std::get_if<Json::Object>(&value.data);
    if (!out) throw SessionFormatError("expected schema-1 object");
    return *out;
}

inline void absent(const Json::Object& value, const char* key)
{
    if (value.count(key))
        throw SessionFormatError(std::string("unexpected schema-2 field: ") + key);
}

inline void only(const Json::Object& value,
                 std::initializer_list<std::string_view> keys)
{
    for (const auto& entry : value)
        if (std::find(keys.begin(), keys.end(), std::string_view(entry.first)) ==
            keys.end())
            throw SessionFormatError("unknown schema-1 field: " + entry.first);
}

inline void identity(Json::Object& value)
{
    absent(value, "id");
    absent(value, "label");
    auto& old = object(required(value, "identity"));
    only(old, {"id", "label"});
    value.emplace("id", required(old, "id"));
    if (old.count("label")) value.emplace("label", old.at("label"));
    value.erase("identity");
}

inline void version(Json::Object& value)
{
    auto& old = required(value, "contract_version");
    const auto major = integral<std::uint32_t>(old);
    if (!major) throw SessionFormatError("invalid schema-1 contract major");
    old = Json(version_string({major, 0}));
}

inline void endpoint(Json::Object& parent, const char* field,
                     const char* owner)
{
    auto& old = required(parent, field);
    const auto& fields = as<Json::Object>(old, "schema-1 endpoint object");
    only(fields, {owner, "port"});
    const auto qualified = encode_endpoint(
        as<std::string>(member(fields, owner), "endpoint owner"),
        as<std::string>(member(fields, "port"), "endpoint port"));
    old = Json(qualified);
}

template<class F>
void each(Json::Object& parent, const char* field, F transform,
          bool mandatory = false)
{
    if (!mandatory && !parent.count(field)) return;
    auto& item = required(parent, field);
    auto* array = std::get_if<Json::Array>(&item.data);
    if (!array) throw SessionFormatError(std::string(field) + ": expected array");
    for (std::size_t i = 0; i < array->size(); ++i) {
        try {
            transform(object((*array)[i]));
        } catch (const SessionFormatError& e) {
            throw SessionFormatError(std::string(field) + "[" +
                                     std::to_string(i) + "]: " + e.what());
        }
    }
}

inline void links(Json::Object& value, const char* field, const char* owner,
                  bool source, bool destination)
{
    each(value, field, [&](Json::Object& link) {
        if (source) endpoint(link, "source", owner);
        if (destination) endpoint(link, "destination", owner);
    });
}

inline void graph(Json::Object& value)
{
    identity(value);
    each(value, "modules", [](Json::Object& module) {
        identity(module);
        version(module);
    });
    for (const auto* key : {"audio_inputs", "audio_outputs"})
        each(value, key, identity);
    // Event boundary identities were already flat in schema 1.
    for (const auto* key : {"audio_connections", "event_connections"})
        links(value, key, "module", true, true);
    for (const auto* key : {"audio_input_connections", "event_input_connections"})
        links(value, key, "module", false, true);
    for (const auto* key : {"audio_output_connections", "event_output_connections"})
        links(value, key, "module", true, false);
    for (const auto* key : {"parameters", "parameter_buses"})
        each(value, key, [](Json::Object& parameter) {
            endpoint(parameter, "destination", "module");
        });
}

inline void session(Json::Object& value)
{
    identity(value);
    each(value, "graphs", graph, true);
    each(value, "composites", [](Json::Object& composite) {
        version(composite);
        graph(object(required(composite, "graph")));
        if (composite.count("polyphony")) {
            auto& poly = object(composite.at("polyphony"));
            absent(poly, "voice_interface");
            poly.emplace("voice_interface", Json::Object{
                {"type", Json(std::string(midi1_voice_type))},
                {"version", Json(version_string(midi1_voice_version))}});
        }
    });
    links(value, "audio_connections", "graph", true, true);
    for (const auto* key : {"audio_inputs", "audio_outputs"})
        each(value, key, [](Json::Object& binding) {
            identity(binding);
            endpoint(binding, "endpoint", "graph");
        });
    each(value, "event_inputs", [](Json::Object& queue) {
        identity(queue);
        endpoint(queue, "input", "graph");
    });
}

inline void preset(Json::Object& value)
{
    identity(value);
    each(value, "parameters", [](Json::Object& parameter) {
        absent(parameter, "receiver");
        version(parameter);
        const auto qualified = encode_endpoint(
            as<std::string>(required(parameter, "module"), "module"),
            as<std::string>(required(parameter, "port"), "port"));
        parameter.erase("module");
        parameter.erase("port");
        parameter.emplace("receiver", qualified);
    }, true);
}

inline std::string convert(std::string_view text, const ModuleRegistry* registry,
                           JsonStyle style)
{
    auto json = Parser(text).parse();
    auto& root = object(json);
    if (integral<std::uint32_t>(required(root, "schema_version")) != 1)
        throw SessionFormatError("migration requires schema version 1");
    const auto format = as<std::string>(required(root, "format"), "format");
    if (format == "grafite.session") {
        session(root);
        root.at("schema_version") = unsigned_number(current_schema_version);
    } else if (format == "grafite.preset") {
        preset(root);
        root.at("schema_version") = unsigned_number(current_preset_version);
    } else {
        throw SessionFormatError("unsupported migration format: " + format);
    }

    // Validate the transformed document with the current strict codec.
    // Return the transformed tree, NOT a serialization of decoded values:
    // decimal option tokens can denote exact int64 values when a provider
    // descriptor is consulted later. Retain all original number spellings.
    const auto converted = Writer(style == JsonStyle::readable).write(json);
    if (format == "grafite.session") {
        if (registry) (void)deserialize_session(converted, *registry);
        else (void)deserialize_session(converted);
    } else {
        (void)deserialize_preset(converted);
    }
    return converted;
}

}  // namespace detail::migration

/// Explicit schema-1 session/preset conversion. No graph creation, no
/// default materialization, no mutation of the input. The registry-free
/// overload validates option lexical variants; use the descriptor-aware
/// overload for files containing registry-specific number spellings.
[[nodiscard]] inline std::string migrate_schema1(
    std::string_view text, JsonStyle style = JsonStyle::readable)
{
    return detail::migration::convert(text, nullptr, style);
}

[[nodiscard]] inline std::string migrate_schema1(
    std::string_view text, const ModuleRegistry& registry,
    JsonStyle style = JsonStyle::readable)
{
    return detail::migration::convert(text, &registry, style);
}

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_SCHEMA_MIGRATION_HPP
