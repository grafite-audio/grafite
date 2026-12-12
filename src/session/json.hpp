// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_DETAIL_JSON_HPP
#define GRAFITE_SESSION_DETAIL_JSON_HPP

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include "grafite/session/json_format.hpp"
#include "../common/bounded_json.hpp"

namespace grafite::session {

namespace detail {

inline constexpr std::size_t max_string_bytes = 1024 * 1024;
inline constexpr std::size_t max_values = 250000;
inline constexpr std::size_t max_depth = 48;
inline constexpr std::size_t max_number_bytes = 128;

using grafite::detail::json::Json;
using grafite::detail::json::Number;
using grafite::detail::json::valid_utf8;
using grafite::detail::json::append_utf8;

// Preserve the session codec's original syntax, limits and exception type.
class Parser : public grafite::detail::json::Parser<SessionFormatError> {
public:
    explicit Parser(std::string_view input)
        : grafite::detail::json::Parser<SessionFormatError>(input,
              {max_document_bytes, max_string_bytes, max_values,
               max_depth, max_number_bytes}) {}
};

inline Json integer(std::int64_t n) { return Number{std::to_string(n)}; }
inline Json unsigned_number(std::uint64_t n) { return Number{std::to_string(n)}; }

inline Json real(double n)
{
    if (!std::isfinite(n)) throw SessionFormatError("nonfinite real");
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(std::numeric_limits<double>::max_digits10) << n;
    return Number{stream.str()};
}

template<class T>
const T& as(const Json& value, const char* expected)
{
    const auto* p = std::get_if<T>(&value.data);
    if (!p) throw SessionFormatError(std::string("expected ") + expected);
    return *p;
}

template<class T>
T integral(const Json& value)
{
    const auto& text = as<Number>(value, "integer").text;
    T result{};
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
        throw SessionFormatError("invalid or out-of-range integer");
    return result;
}

template<class T>
T parse_real(const std::string& text)
{
    T result = 0;
    if constexpr (requires(const char* b, const char* e, T& n) {
        std::from_chars(b, e, n);
    }) {
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(),
                                            result);
        if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
            throw SessionFormatError("invalid or out-of-range real");
    } else {
        // Classic-locale fallback for older standard libraries (GCC 10).
        std::istringstream stream(text);
        stream.imbue(std::locale::classic());
        stream >> result;
        if (!stream.eof()) throw SessionFormatError("invalid real");
        // Some conversion implementations report ERANGE for a nonzero
        // subnormal result. Retain the rounded value, not overflow.
        if (!stream && std::fpclassify(result) != FP_SUBNORMAL) {
            if constexpr (std::numeric_limits<long double>::min_exponent <
                          std::numeric_limits<T>::min_exponent) {
                std::istringstream wide(text);
                wide.imbue(std::locale::classic());
                long double n = 0;
                wide >> n;
                if (!wide || !wide.eof() ||
                    std::abs(n) > std::numeric_limits<T>::max())
                    throw SessionFormatError("invalid or out-of-range real");
                result = static_cast<T>(n);
            } else throw SessionFormatError("invalid or out-of-range real");
        }
    }
    if (!std::isfinite(result)) throw SessionFormatError("nonfinite real");
    // Reject nonzero tokens that silently underflow all the way to zero.
    if (result == 0) {
        const auto end = text.find_first_of("eE");
        if (text.substr(0, end).find_first_of("123456789") != std::string::npos)
            throw SessionFormatError("real underflow");
    }
    return result;
}

inline double floating(const Json& value)
{
    return parse_real<double>(as<Number>(value, "number").text);
}

class Writer {
public:
    explicit Writer(bool pretty) : pretty_(pretty) {}

    std::string write(const Json& json)
    {
        value(json, 0);
        append("\n");
        return std::move(out_);
    }

private:
    void append(std::string_view text)
    {
        if (text.size() > max_document_bytes - out_.size())
            throw SessionFormatError("JSON document size limit");
        out_.append(text);
    }

    void newline(std::size_t depth)
    {
        if (pretty_) {
            append("\n");
            append(std::string(depth * 2, ' '));
        }
    }

    void string(std::string_view s)
    {
        if (s.size() > max_string_bytes || !valid_utf8(s))
            throw SessionFormatError("invalid UTF-8 or string size limit");
        append("\"");
        constexpr char hex[] = "0123456789abcdef";
        for (char c : s) {
            const auto u = static_cast<unsigned char>(c);
            switch (c) {
            case '"': append("\\\""); break;
            case '\\': append("\\\\"); break;
            case '\n': append("\\n"); break;
            case '\r': append("\\r"); break;
            case '\t': append("\\t"); break;
            default:
                if (u < 0x20) {
                    const char escape[] = {'\\', 'u', '0', '0', hex[u >> 4], hex[u & 15]};
                    append(std::string_view(escape, sizeof(escape)));
                } else append(std::string_view(&c, 1));
            }
        }
        append("\"");
    }

    void value(const Json& json, std::size_t depth)
    {
        if (depth > max_depth || ++count_ > max_values)
            throw SessionFormatError("JSON structure limit");
        if (const auto* n = std::get_if<Number>(&json.data)) append(n->text);
        else if (const auto* s = std::get_if<std::string>(&json.data)) string(*s);
        else if (const auto* a = std::get_if<Json::Array>(&json.data)) {
            append("[");
            bool first = true;
            for (const auto& item : *a) {
                if (!first) append(",");
                first = false;
                newline(depth + 1);
                value(item, depth + 1);
            }
            if (!a->empty()) newline(depth);
            append("]");
        } else if (const auto* o = std::get_if<Json::Object>(&json.data)) {
            append("{");
            bool first = true;
            for (const auto& item : *o) {
                if (!first) append(",");
                first = false;
                newline(depth + 1);
                string(item.first);
                append(pretty_ ? ": " : ":");
                value(item.second, depth + 1);
            }
            if (!o->empty()) newline(depth);
            append("}");
        } else if (const auto* b = std::get_if<bool>(&json.data))
            append(*b ? "true" : "false");
        else append("null");
    }

    bool pretty_;
    std::string out_;
    std::size_t count_ = 0;
};

}  // namespace detail
}  // namespace grafite::session

#endif  // GRAFITE_SESSION_DETAIL_JSON_HPP
