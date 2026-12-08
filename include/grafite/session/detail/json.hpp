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

namespace grafite::session {

/// Syntax, schema or serialization error; never raised in audio processing.
class SessionFormatError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

namespace detail {

inline constexpr std::size_t max_document_bytes = 8 * 1024 * 1024;
inline constexpr std::size_t max_string_bytes = 1024 * 1024;
inline constexpr std::size_t max_values = 250000;
inline constexpr std::size_t max_depth = 48;
inline constexpr std::size_t max_number_bytes = 128;

struct Number { std::string text; };

/// Private JSON tree. Number tokens retain integer precision and lexical
/// representation. This is not a public general-purpose JSON API.
struct Json {
    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json>;
    std::variant<std::nullptr_t, bool, Number, std::string, Array, Object> data;
    Json() : data(nullptr) {}
    Json(bool v) : data(v) {}
    Json(Number v) : data(std::move(v)) {}
    Json(std::string v) : data(std::move(v)) {}
    Json(const char* v) : data(std::string(v)) {}
    Json(Array v) : data(std::move(v)) {}
    Json(Object v) : data(std::move(v)) {}
};

inline bool valid_utf8(std::string_view s) noexcept
{
    std::size_t i = 0;
    while (i < s.size()) {
        const auto first = static_cast<unsigned char>(s[i++]);
        if (first < 0x80) continue;
        unsigned n = 0, cp = 0, minimum = 0;
        if (first >= 0xc2 && first <= 0xdf) {
            n = 1; cp = first & 0x1f; minimum = 0x80;
        } else if (first >= 0xe0 && first <= 0xef) {
            n = 2; cp = first & 0x0f; minimum = 0x800;
        } else if (first >= 0xf0 && first <= 0xf4) {
            n = 3; cp = first & 0x07; minimum = 0x10000;
        } else return false;
        if (n > s.size() - i) return false;
        for (unsigned j = 0; j < n; ++j) {
            const auto c = static_cast<unsigned char>(s[i++]);
            if ((c & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (c & 0x3f);
        }
        if (cp < minimum || cp > 0x10ffff ||
            (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    return true;
}

inline void append_utf8(std::string& out, unsigned cp)
{
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) {
        out += static_cast<char>(0xc0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3f));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xe0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (cp & 0x3f));
    } else {
        out += static_cast<char>(0xf0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3f));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (cp & 0x3f));
    }
}

class Parser {
public:
    explicit Parser(std::string_view input) : input_(input)
    {
        if (input.size() > max_document_bytes) fail("document size limit");
    }

    Json parse()
    {
        auto result = value(0);
        space();
        if (pos_ != input_.size()) fail("trailing data");
        return result;
    }

private:
    [[noreturn]] void fail(const char* message) const
    {
        throw SessionFormatError("JSON byte " + std::to_string(pos_) +
                                 ": " + message);
    }

    char peek() const noexcept
    {
        return pos_ < input_.size() ? input_[pos_] : '\0';
    }

    bool take(char c) noexcept
    {
        if (pos_ == input_.size() || input_[pos_] != c) return false;
        ++pos_;
        return true;
    }

    void expect(char c)
    {
        if (!take(c)) fail("unexpected character or end of input");
    }

    void space() noexcept
    {
        while (peek() == ' ' || peek() == '\t' ||
               peek() == '\r' || peek() == '\n') ++pos_;
    }

    static bool digit(char c) noexcept { return c >= '0' && c <= '9'; }

    void literal(std::string_view s)
    {
        if (input_.substr(pos_, s.size()) != s) fail("invalid literal");
        pos_ += s.size();
    }

    unsigned hex4()
    {
        unsigned result = 0;
        for (unsigned i = 0; i < 4; ++i) {
            const char c = peek();
            unsigned v = 0;
            if (c >= '0' && c <= '9') v = static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') v = static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v = static_cast<unsigned>(c - 'A' + 10);
            else fail("invalid Unicode escape");
            ++pos_;
            result = (result << 4) | v;
        }
        return result;
    }

    std::string string()
    {
        expect('"');
        std::string out;
        while (!take('"')) {
            if (pos_ == input_.size()) fail("unterminated string");
            const auto c = static_cast<unsigned char>(input_[pos_++]);
            if (c < 0x20) fail("unescaped control character");
            if (c != '\\') out += static_cast<char>(c);
            else {
                if (pos_ == input_.size()) fail("unterminated escape");
                switch (input_[pos_++]) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    auto cp = hex4();
                    if (cp >= 0xd800 && cp <= 0xdbff) {
                        expect('\\'); expect('u');
                        const auto low = hex4();
                        if (low < 0xdc00 || low > 0xdfff)
                            fail("invalid surrogate pair");
                        cp = 0x10000 + ((cp - 0xd800) << 10) + low - 0xdc00;
                    } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                        fail("unpaired low surrogate");
                    }
                    append_utf8(out, cp);
                    break;
                }
                default: fail("invalid string escape");
                }
            }
            if (out.size() > max_string_bytes) fail("string size limit");
        }
        if (!valid_utf8(out)) fail("invalid UTF-8");
        return out;
    }

    Number number()
    {
        const auto start = pos_;
        take('-');
        if (take('0')) {
            if (digit(peek())) fail("leading zero");
        } else {
            if (!digit(peek())) fail("expected number");
            while (digit(peek())) ++pos_;
        }
        if (take('.')) {
            if (!digit(peek())) fail("missing fractional digits");
            while (digit(peek())) ++pos_;
        }
        if (take('e') || take('E')) {
            if (!take('+')) take('-');
            if (!digit(peek())) fail("missing exponent digits");
            while (digit(peek())) ++pos_;
        }
        if (pos_ - start > max_number_bytes) fail("number size limit");
        return {std::string(input_.substr(start, pos_ - start))};
    }

    Json value(std::size_t depth)
    {
        if (depth > max_depth || ++count_ > max_values)
            fail("JSON structure limit");
        space();
        switch (peek()) {
        case '"': return Json(string());
        case 'n': literal("null"); return Json();
        case 't': literal("true"); return Json(true);
        case 'f': literal("false"); return Json(false);
        case '[': {
            ++pos_;
            Json::Array out;
            space();
            if (take(']')) return Json(std::move(out));
            do {
                out.push_back(value(depth + 1));
                space();
                if (take(']')) return Json(std::move(out));
                expect(',');
            } while (true);
        }
        case '{': {
            ++pos_;
            Json::Object out;
            space();
            if (take('}')) return Json(std::move(out));
            do {
                space();
                auto key = string();
                space(); expect(':');
                if (out.count(key)) fail("duplicate object member");
                out.emplace(std::move(key), value(depth + 1));
                space();
                if (take('}')) return Json(std::move(out));
                expect(',');
            } while (true);
        }
        default: return Json(number());
        }
    }

    std::string_view input_;
    std::size_t pos_ = 0, count_ = 0;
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
