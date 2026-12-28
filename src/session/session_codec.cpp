// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <set>
#include <type_traits>

#include "grafite/session/session_json.hpp"
#include "grafite/session/preset_json.hpp"
#include "grafite/session/schema_migration.hpp"
#include "json.hpp"

namespace grafite::session {


namespace detail {

template<class T> struct Codec;
template<class T> Json encode(const T& value);
template<class T> T decode(const Json& value,
                           const ModuleRegistry* registry = nullptr);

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
        if (const auto* p = std::get_if<std::int64_t>(&value)) {
            out.emplace(entry.first, integer(*p));
        } else if (const auto* p = std::get_if<double>(&value)) {
            auto number = real(*p);
            auto& text = std::get<Number>(number.data).text;
            // Preserve a real variant without a registry, even for
            // integral-valued doubles and negative zero.
            if (text.find_first_of(".eE") == std::string::npos) text += ".0";
            out.emplace(entry.first, std::move(number));
        } else {
            out.emplace(entry.first, std::get<std::string>(value));
        }
    }
    return out;
}

inline bool real_token(const Number& number) noexcept
{
    return number.text.find_first_of(".eE") != std::string::npos;
}

/// The parser has already checked JSON number grammar and token size.
/// Resolve an integer from the exact decimal token, without rounding it
/// through binary64. Exponents are saturated outside a useful range.
inline std::int64_t exact_integer(const Json& value)
{
    const auto& number = as<Number>(value, "number");
    if (!real_token(number)) return integral<std::int64_t>(value);
    const auto& text = number.text;
    const bool negative = text.front() == '-';
    const auto exponent_pos = text.find_first_of("eE");
    const auto mantissa_end = exponent_pos == std::string::npos
        ? text.size() : exponent_pos;
    std::string digits;
    int fraction = 0;
    bool after_point = false;
    for (std::size_t i = negative ? 1 : 0; i < mantissa_end; ++i) {
        if (text[i] == '.') { after_point = true; continue; }
        digits += text[i];
        if (after_point) ++fraction;
    }
    const auto first = digits.find_first_not_of('0');
    if (first == std::string::npos) return 0;
    digits.erase(0, first);
    int exponent = 0;
    if (exponent_pos != std::string::npos) {
        auto i = exponent_pos + 1;
        const bool minus = text[i] == '-';
        if (minus || text[i] == '+') ++i;
        for (; i < text.size(); ++i) {
            if (exponent < 1000)
                exponent = std::min(1000, exponent * 10 + text[i] - '0');
        }
        if (minus) exponent = -exponent;
    }
    const int shift = exponent - fraction;
    if (shift < 0) {
        const auto remove = static_cast<std::size_t>(-shift);
        if (remove >= digits.size() ||
            digits.find_first_not_of('0', digits.size() - remove) !=
                std::string::npos)
            throw SessionFormatError("integer option is not mathematically integral");
        digits.resize(digits.size() - remove);
    } else {
        if (digits.size() + static_cast<std::size_t>(shift) > 19)
            throw SessionFormatError("integer option out of range");
        digits.append(static_cast<std::size_t>(shift), '0');
    }
    if (digits.size() > 19) throw SessionFormatError("integer option out of range");
    if (negative) digits.insert(digits.begin(), '-');
    return integral<std::int64_t>(Json(Number{std::move(digits)}));
}

/// An integer spelling must fit the int64 variant and convert to double
/// without losing integer precision. The upper bound is exclusive:
/// INT64_MAX rounds to 2^63, where a cast back would be undefined.
inline double exact_real(const Json& value)
{
    const auto& number = as<Number>(value, "number");
    if (real_token(number)) return floating(value);
    const auto n = integral<std::int64_t>(value);
    const auto x = static_cast<double>(n);
    constexpr double limit = 0x1p63;
    if (x >= limit || x < -limit || static_cast<std::int64_t>(x) != n)
        throw SessionFormatError("integer option not exactly representable as real");
    // Preserve the negative sign of the spelling -0 as well.
    return n == 0 ? floating(value) : x;
}

inline ModuleValue decode_option(const Json& value, const ModuleValue* expected)
{
    if (expected) {
        if (std::holds_alternative<std::int64_t>(*expected))
            return exact_integer(value);
        if (std::holds_alternative<double>(*expected))
            return exact_real(value);
        return as<std::string>(value, "string option");
    }
    if (const auto* s = std::get_if<std::string>(&value.data)) return *s;
    if (const auto* n = std::get_if<Number>(&value.data)) {
        if (real_token(*n)) return floating(value);
        return integral<std::int64_t>(value);
    }
    throw SessionFormatError("expected numeric or string option");
}

inline ModuleConfig decode_config(const Json& json,
                                  const ModuleDescriptor* descriptor = nullptr)
{
    ModuleConfig out;
    for (const auto& entry : as<Json::Object>(json, "configuration object")) {
        try {
            const ModuleValue* expected = nullptr;
            if (descriptor) {
                for (const auto& option : descriptor->options) {
                    if (option.key == entry.first) {
                        expected = &option.default_value;
                        break;
                    }
                }
                if (!expected) throw SessionFormatError("unknown module option");
            }
            out.emplace(entry.first, decode_option(entry.second, expected));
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

    template<class T>
    void optional_object(const char* key, const std::optional<T>& value)
    {
        if (value) (*this)(key, *value);
    }

    void literal(const char* key, const char* value) { (*this)(key, std::string(value)); }

    void config(const char* key, const std::string&, const ModuleConfig& value)
    {
        optional(key, value);
    }
};

struct ObjectReader {
    explicit ObjectReader(const Json& value, const ModuleRegistry* modules)
        : object(as<Json::Object>(value, "object")), registry(modules) {}

    template<class T>
    void operator()(const char* key, T& value)
    {
        try {
            value = decode<T>(member(object, key), registry);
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

    template<class T>
    void optional_object(const char* key, std::optional<T>& value)
    {
        if (object.count(key)) {
            T item{};
            (*this)(key, item);
            value = std::move(item);
        }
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

    // Resolve raw configuration numbers against the registered descriptor
    // before decoding the lexical variant. No factory is called here.
    void config(const char* key, const std::string& type, ModuleConfig& value)
    {
        const auto* descriptor = registry ? registry->find(type) : nullptr;
        if (registry && !descriptor)
            throw SessionFormatError("unknown module type: " + type);
        if (!object.count(key)) return;
        try {
            value = decode_config(member(object, key), descriptor);
            // Validate enumerated choices and other registry constraints,
            // but retain omitted options rather than materializing defaults.
            if (registry) (void)registry->resolve(type, value);
            consumed.insert(key);
        } catch (const std::invalid_argument& e) {
            throw SessionFormatError(std::string(key) + ": " + e.what());
        } catch (const SessionFormatError& e) {
            throw SessionFormatError(std::string(key) + ": " + e.what());
        }
    }

    const Json::Object& object;
    const ModuleRegistry* registry;
    std::set<std::string> consumed;
};

// Canonical decimal major.minor, no signs, whitespace or leading zeroes.
inline ContractVersion decode_contract_version(const Json& value)
{
    const auto& text = as<std::string>(value, "contract version string");
    const auto dot = text.find('.');
    if (dot == std::string::npos || text.find('.', dot + 1) != std::string::npos)
        throw SessionFormatError("invalid contract version");
    const auto part = [](std::string_view digits) {
        std::uint32_t number{};
        if (digits.empty() || (digits.size() > 1 && digits.front() == '0') ||
            digits.find_first_not_of("0123456789") != std::string_view::npos)
            throw SessionFormatError("invalid contract version component");
        const auto result = std::from_chars(digits.data(),
                                            digits.data() + digits.size(), number);
        if (result.ec != std::errc{} || result.ptr != digits.data() + digits.size())
            throw SessionFormatError("contract version component out of range");
        return number;
    };
    const ContractVersion version{part(std::string_view(text).substr(0, dot)),
                                  part(std::string_view(text).substr(dot + 1))};
    if (!version) throw SessionFormatError("invalid contract version: major must be positive");
    return version;
}

inline std::string encode_endpoint(std::string_view owner, std::string_view port)
{
    if (!valid_key(owner) || !valid_key(port))
        throw SessionFormatError("invalid endpoint key");
    return std::string(owner) + ":" + std::string(port);
}

inline std::pair<std::string, std::string> decode_endpoint(const Json& value)
{
    const auto& text = as<std::string>(value, "endpoint string");
    const auto colon = text.find(':');
    if (colon == std::string::npos)
        throw SessionFormatError("endpoint requires owner:port");
    auto owner = text.substr(0, colon);
    auto port = text.substr(colon + 1);
    if (!valid_key(owner) || !valid_key(port))
        throw SessionFormatError("invalid endpoint key");
    return {std::move(owner), std::move(port)};
}

template<class T> struct IsVector : std::false_type {};
template<class T, class A> struct IsVector<std::vector<T, A>> : std::true_type {};

template<class T>
Json encode(const T& value)
{
    if constexpr (std::is_same_v<T, std::string>) return Json(value);
    else if constexpr (std::is_same_v<T, ContractVersion>) {
        if (!value) throw SessionFormatError("invalid contract version: major must be positive");
        return Json(version_string(value));
    }
    else if constexpr (std::is_same_v<T, Endpoint>)
        return Json(encode_endpoint(value.module, value.port));
    else if constexpr (std::is_same_v<T, BoundaryEndpoint>)
        return Json(encode_endpoint(value.graph, value.port));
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
T decode(const Json& value, const ModuleRegistry* registry)
{
    if constexpr (std::is_same_v<T, std::string>)
        return as<std::string>(value, "string");
    else if constexpr (std::is_same_v<T, ContractVersion>)
        return decode_contract_version(value);
    else if constexpr (std::is_same_v<T, Endpoint> ||
                       std::is_same_v<T, BoundaryEndpoint>) {
        auto [owner, port] = decode_endpoint(value);
        return T{std::move(owner), std::move(port)};
    }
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
                out.push_back(decode<typename T::value_type>(array[i], registry));
            } catch (const SessionFormatError& e) {
                throw SessionFormatError("[" + std::to_string(i) + "]: " + e.what());
            }
        }
        return out;
    } else {
        T out{};
        ObjectReader reader(value, registry);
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
        Codec<Identity>::fields(a, v.identity);
        a("type", v.type);
        a("contract_version", v.contract_version);
        a.config("config", v.type, v.config);
    }
};

template<> struct Codec<AudioBoundary> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        Codec<Identity>::fields(a, v.identity);
        a("channels", v.channels);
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

template<> struct Codec<DomainDelayedAudioLinkDefinition> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("source", v.source);
        a("destination", v.destination);
        a("delay_frames", v.delay_frames);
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
        Codec<Identity>::fields(a, v.identity);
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

template<> struct Codec<VoiceInterface> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("type", v.type);
        a("version", v.version);
        if (!is_midi1_voice(v))
            throw SessionFormatError("unsupported voice interface");
    }
};

template<> struct Codec<PolyphonyDefinition> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("voice_interface", v.voice_interface);
        a("voices", v.voices);
        a("reserve", v.reserve);
        a("channels", v.channels);
        a("channel", v.channel);
        a("master_gain", v.master_gain);
        a("bend_range", v.bend_range);
        a("smoothing_seconds", v.smoothing_seconds);
        a("mix", v.mix);
        a("steal_seconds", v.steal_seconds);
        a("overlap_seconds", v.overlap_seconds);
        a.optional_object("parameter_keys", v.parameter_keys);
        if (v.parameter_keys && *v.parameter_keys != "local" &&
            *v.parameter_keys != "qualified")
            throw SessionFormatError("invalid voice parameter key mode");
    }
};

template<> struct Codec<CompositeDefinition> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("type", v.type);
        a("contract_version", v.contract_version);
        a("graph", v.graph);
        a.optional_object("polyphony", v.polyphony);
    }
};

template<> struct Codec<AudioBinding> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        Codec<Identity>::fields(a, v.identity);
        a("endpoint", v.endpoint);
    }
};

template<> struct Codec<EventQueue> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        Codec<Identity>::fields(a, v.identity);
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

template<> struct Codec<ParameterValue> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a("graph", v.graph);
        a("input", v.input);
        a("parameter", v.parameter);
        a("value", v.value);
    }
};

template<> struct Codec<SessionDefinition> {
    template<class A, class V>
    static void fields(A& a, V& v)
    {
        a.literal("format", "grafite.session");
        a("schema_version", v.schema_version);
        Codec<Identity>::fields(a, v.identity);
        a("processing", v.processing);
        a("graphs", v.graphs);
        a.optional("composites", v.composites);
        a.optional("audio_connections", v.audio_connections);
        a.optional("delayed_audio_connections", v.delayed_audio_connections);
        a.optional("audio_inputs", v.audio_inputs);
        a.optional("audio_outputs", v.audio_outputs);
        a.optional("event_inputs", v.event_inputs);
        a.optional("parameter_state", v.parameter_state);
    }
};

inline void check_schema(std::uint32_t version)
{
    if (version != current_schema_version)
        throw SessionFormatError("unsupported session schema version: " +
                                 std::to_string(version));
}

}  // namespace detail


/// Deterministic UTF-8 JSON, preserving array/declaration order and exact
/// configuration variant types. Structural serialization only; use
/// SessionBuilder to validate graph semantics. Setup/control side only.
std::string serialize_session(
    const SessionDefinition& definition, JsonStyle style)
{
    detail::check_schema(definition.schema_version);
    return detail::Writer(style == JsonStyle::readable).write(
        detail::encode(definition));
}

namespace detail {

inline SessionDefinition decode_session(std::string_view text,
                                        const ModuleRegistry* registry)
{
    const auto json = detail::Parser(text).parse();
    const auto& object = detail::as<detail::Json::Object>(json, "session object");
    if (detail::as<std::string>(detail::member(object, "format"), "format") !=
        "grafite.session") throw SessionFormatError("unexpected session format");
    detail::check_schema(detail::integral<std::uint32_t>(
        detail::member(object, "schema_version")));
    // The local type names are known before decoding any graph. Add
    // descriptor-only placeholders to a private registry for strict
    // option decoding; their factories are never called by the parser.
    if (registry && object.count("composites")) {
        ModuleRegistry augmented = *registry;
        const auto& items = as<Json::Array>(
            member(object, "composites"), "array");
        for (const auto& item : items) {
            const auto& fields = as<Json::Object>(item, "composite object");
            const auto& type = as<std::string>(member(fields, "type"), "string");
            try {
                augmented.register_module({type, type, {}},
                    [](const ModuleConfig&) -> std::unique_ptr<Node> {
                        throw std::logic_error("JSON descriptor only");
                    });
            } catch (const std::invalid_argument& e) {
                throw SessionFormatError(e.what());
            }
        }
        return detail::decode<SessionDefinition>(json, &augmented);
    }
    return detail::decode<SessionDefinition>(json, registry);
}

}  // namespace detail

/// Registry-independent structural decoding. Integer spelling maps to
/// int64, decimal/exponent spelling to double, and strings to strings.
/// No factory or runtime creation. Unknown fields/versions reject.
SessionDefinition deserialize_session(std::string_view text)
{
    return detail::decode_session(text, nullptr);
}

/// Preferred for editable session files. Resolve constructor option types
/// from the registry, including exact numeric cross-type conversion.
/// Unknown modules/options reject; graph semantics and contract versions
/// still require SessionBuilder. The C++ ModuleRegistry API remains strict.
SessionDefinition deserialize_session(
    std::string_view text, const ModuleRegistry& registry)
{
    return detail::decode_session(text, &registry);
}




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

std::string serialize_preset(
    const PresetDefinition& preset, JsonStyle style)
{
    detail::check_preset(preset);
    return detail::Writer(style == JsonStyle::readable).write(
        detail::encode(preset));
}

PresetDefinition deserialize_preset(std::string_view text)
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
    absent(value, "delayed_audio_connections");
    identity(value);
    each(value, "graphs", graph, true);
    each(value, "composites", [](Json::Object& composite) {
        version(composite);
        graph(object(required(composite, "graph")));
        if (composite.count("polyphony")) {
            auto& poly = object(composite.at("polyphony"));
            absent(poly, "voice_interface");
            absent(poly, "parameter_keys");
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
std::string migrate_schema1(
    std::string_view text, JsonStyle style)
{
    return detail::migration::convert(text, nullptr, style);
}

std::string migrate_schema1(
    std::string_view text, const ModuleRegistry& registry,
    JsonStyle style)
{
    return detail::migration::convert(text, &registry, style);
}

}  // namespace grafite::session
