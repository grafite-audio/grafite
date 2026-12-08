// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_SESSION_JSON_HPP
#define GRAFITE_SESSION_SESSION_JSON_HPP

#include <set>
#include <type_traits>

#include "grafite/session/session_definition.hpp"
#include "grafite/session/detail/json.hpp"

namespace grafite::session {

namespace detail {

template<class T> struct Codec;
template<class T> Json encode(const T& value);
template<class T> T decode(const Json& value);

inline const Json& member(const Json::Object& object, const std::string& key)
{
    const auto it = object.find(key);
    if (it == object.end()) throw SessionFormatError("missing field: " + key);
    return it->second;
}

inline Json encode_config(const ModuleConfig& config)
{
    Json::Object out;
    for (const auto& entry : config) {
        const auto& value = entry.second;
        if (const auto* p = std::get_if<std::int64_t>(&value))
            out.emplace(entry.first, Json::Object{{"integer", integer(*p)}});
        else if (const auto* p = std::get_if<double>(&value))
            out.emplace(entry.first, Json::Object{{"real", real(*p)}});
        else
            out.emplace(entry.first, Json::Object{{"string", std::get<std::string>(value)}});
    }
    return out;
}

inline ModuleConfig decode_config(const Json& json)
{
    ModuleConfig out;
    for (const auto& entry : as<Json::Object>(json, "configuration object")) {
        try {
            const auto& tagged = as<Json::Object>(entry.second, "typed option");
            if (tagged.size() != 1) throw SessionFormatError("expected one type tag");
            const auto& item = *tagged.begin();
            if (item.first == "integer")
                out.emplace(entry.first, integral<std::int64_t>(item.second));
            else if (item.first == "real")
                out.emplace(entry.first, floating(item.second));
            else if (item.first == "string")
                out.emplace(entry.first, as<std::string>(item.second, "string"));
            else throw SessionFormatError("unknown option type: " + item.first);
        } catch (const SessionFormatError& e) {
            throw SessionFormatError(entry.first + ": " + e.what());
        }
    }
    return out;
}

/// One field declaration drives both directions of the schema. Optional
/// fields retain the C++ defaults and empty arrays are omitted on write.
struct ObjectWriter {
    Json::Object object;

    template<class T>
    void operator()(const char* key, const T& value)
    {
        try {
            object.emplace(key, encode(value));
        } catch (const SessionFormatError& e) {
            throw SessionFormatError(std::string(key) + ": " + e.what());
        }
    }

    template<class T>
    void optional(const char* key, const T& value)
    {
        if (!value.empty()) (*this)(key, value);
    }

    void literal(const char* key, const char* value) { (*this)(key, std::string(value)); }
};

struct ObjectReader {
    explicit ObjectReader(const Json& value)
        : object(as<Json::Object>(value, "object")) {}

    template<class T>
    void operator()(const char* key, T& value)
    {
        try {
            value = decode<T>(member(object, key));
            consumed.insert(key);
        } catch (const SessionFormatError& e) {
            throw SessionFormatError(std::string(key) + ": " + e.what());
        }
    }

    template<class T>
    void optional(const char* key, T& value)
    {
        if (object.count(key)) (*this)(key, value);
    }

    void literal(const char* key, const char* expected)
    {
        std::string actual;
        (*this)(key, actual);
        if (actual != expected)
            throw SessionFormatError(std::string(key) + ": unexpected format");
    }

    void finish() const
    {
        for (const auto& item : object)
            if (!consumed.count(item.first))
                throw SessionFormatError("unknown field: " + item.first);
    }

    const Json::Object& object;
    std::set<std::string> consumed;
};

template<class T> struct IsVector : std::false_type {};
template<class T, class A> struct IsVector<std::vector<T, A>> : std::true_type {};

template<class T>
Json encode(const T& value)
{
    if constexpr (std::is_same_v<T, std::string>) return Json(value);
    else if constexpr (std::is_same_v<T, ModuleConfig>) return encode_config(value);
    else if constexpr (std::is_same_v<T, double>) return real(value);
    else if constexpr (std::is_integral_v<T> && std::is_unsigned_v<T>)
        return unsigned_number(value);
    else if constexpr (IsVector<T>::value) {
        Json::Array array;
        if (value.size() > max_values) throw SessionFormatError("array size limit");
        array.reserve(value.size());
        for (std::size_t i = 0; i < value.size(); ++i) {
            try {
                array.push_back(encode(value[i]));
            } catch (const SessionFormatError& e) {
                throw SessionFormatError("[" + std::to_string(i) + "]: " + e.what());
            }
        }
        return array;
    } else {
        ObjectWriter writer;
        Codec<T>::fields(writer, value);
        return std::move(writer.object);
    }
}

template<class T>
T decode(const Json& value)
{
    if constexpr (std::is_same_v<T, std::string>)
        return as<std::string>(value, "string");
    else if constexpr (std::is_same_v<T, ModuleConfig>) return decode_config(value);
    else if constexpr (std::is_same_v<T, double>) return floating(value);
    else if constexpr (std::is_integral_v<T> && std::is_unsigned_v<T>)
        return integral<T>(value);
    else if constexpr (IsVector<T>::value) {
        const auto& array = as<Json::Array>(value, "array");
        T out;
        out.reserve(array.size());
        for (std::size_t i = 0; i < array.size(); ++i) {
            try {
                out.push_back(decode<typename T::value_type>(array[i]));
            } catch (const SessionFormatError& e) {
                throw SessionFormatError("[" + std::to_string(i) + "]: " + e.what());
            }
        }
        return out;
    } else {
        T out{};
        ObjectReader reader(value);
        Codec<T>::fields(reader, out);
        reader.finish();
        return out;
    }
}

template<> struct Codec<Identity> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("id", v.id);
        a.optional("label", v.label);
    }
};

template<> struct Codec<ModuleDefinition> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("identity", v.identity);
        a("type", v.type);
        a("contract_version", v.contract_version);
        a.optional("config", v.config);
    }
};

template<> struct Codec<AudioBoundary> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("identity", v.identity);
        a("channels", v.channels);
    }
};

template<> struct Codec<Endpoint> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("module", v.module);
        a("port", v.port);
    }
};

template<> struct Codec<BoundaryEndpoint> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("graph", v.graph);
        a("port", v.port);
    }
};

template<class S, class D> struct Codec<GraphLinkDefinition<S, D>> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("source", v.source);
        a("destination", v.destination);
    }
};

template<> struct Codec<ParameterExposure> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("input", v.input);
        a("destination", v.destination);
        a("parameter", v.parameter);
    }
};

template<> struct Codec<ParameterBusExposure> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("input", v.input);
        a("destination", v.destination);
    }
};

template<> struct Codec<GraphDefinition> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("identity", v.identity);
        a.optional("modules", v.modules);
        a.optional("audio_inputs", v.audio_inputs);
        a.optional("audio_outputs", v.audio_outputs);
        a.optional("event_inputs", v.event_inputs);
        a.optional("event_outputs", v.event_outputs);
        a.optional("audio_connections", v.audio_connections);
        a.optional("event_connections", v.event_connections);
        a.optional("audio_input_connections", v.audio_input_connections);
        a.optional("audio_output_connections", v.audio_output_connections);
        a.optional("event_input_connections", v.event_input_connections);
        a.optional("event_output_connections", v.event_output_connections);
        a.optional("parameters", v.parameters);
        a.optional("parameter_buses", v.parameter_buses);
    }
};

template<> struct Codec<AudioBinding> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("identity", v.identity);
        a("endpoint", v.endpoint);
    }
};

template<> struct Codec<EventQueue> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("identity", v.identity);
        a("input", v.input);
        a("capacity", v.capacity);
    }
};

template<> struct Codec<ProcessSpec> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("sample_rate", v.sample_rate);
        a("max_block_size", v.max_block_size);
        a("max_events_per_port", v.max_events_per_port);
    }
};

template<> struct Codec<SessionDefinition> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a.literal("format", "grafite.session");
        a("schema_version", v.schema_version);
        a("identity", v.identity);
        a("processing", v.processing);
        a("graphs", v.graphs);
        a.optional("audio_connections", v.audio_connections);
        a.optional("audio_inputs", v.audio_inputs);
        a.optional("audio_outputs", v.audio_outputs);
        a.optional("event_inputs", v.event_inputs);
    }
};

inline void check_schema(std::uint32_t version)
{
    if (version != current_schema_version)
        throw SessionFormatError("unsupported session schema version: " +
                                 std::to_string(version));
}

}  // namespace detail

enum class JsonStyle { readable, compact };

/// Deterministic UTF-8 JSON, preserving array/declaration order and exact
/// configuration variant types. Structural serialization only; use
/// SessionBuilder to validate graph semantics. Setup/control side only.
[[nodiscard]] inline std::string serialize_session(
    const SessionDefinition& definition, JsonStyle style = JsonStyle::readable)
{
    detail::check_schema(definition.schema_version);
    return detail::Writer(style == JsonStyle::readable).write(
        detail::encode(definition));
}

/// Syntax and schema validation without factories, I/O or runtime creation.
/// Only schema 1 is supported. Unknown fields/versions reject, never
/// silently disappear. Semantic validation is a separate build operation.
[[nodiscard]] inline SessionDefinition deserialize_session(std::string_view text)
{
    const auto json = detail::Parser(text).parse();
    const auto& object = detail::as<detail::Json::Object>(json, "session object");
    if (detail::as<std::string>(detail::member(object, "format"), "format") !=
        "grafite.session") throw SessionFormatError("unexpected session format");
    detail::check_schema(detail::integral<std::uint32_t>(
        detail::member(object, "schema_version")));
    return detail::decode<SessionDefinition>(json);
}

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_SESSION_JSON_HPP
