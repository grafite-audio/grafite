// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace grafite::detail::json {

// Private shared JSON syntax tree and parser, independent of domain types.
// Each caller sets limits and its own exception type.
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

struct Limits {
    std::size_t document_bytes, string_bytes, values, depth, number_bytes;
};

template<class Error>
class Parser {
public:
    explicit Parser(std::string_view input, Limits limits)
        : input_(input), limits_(limits)
    {
        if (input.size() > limits_.document_bytes) fail("document size limit");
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
        throw Error("JSON byte " + std::to_string(pos_) +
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
            if (out.size() > limits_.string_bytes) fail("string size limit");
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
        if (pos_ - start > limits_.number_bytes) fail("number size limit");
        return {std::string(input_.substr(start, pos_ - start))};
    }

    Json value(std::size_t depth)
    {
        if (depth > limits_.depth || ++count_ > limits_.values)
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
    Limits limits_;
    std::size_t pos_ = 0, count_ = 0;
};

} // namespace grafite::detail::json
