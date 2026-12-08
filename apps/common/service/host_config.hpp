// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "grafite/session/detail/json.hpp"
#include "options.hpp"

namespace grafite::app::service {

namespace host_config {
using session::detail::Json;
using session::detail::as;
using session::detail::integral;

inline std::string text(const Json& value)
{
    const auto& s = as<std::string>(value, "string");
    if (s.empty() || s.size() > 1024 || s.find('\0') != s.npos)
        throw std::invalid_argument("Invalid host configuration string");
    return s;
}

inline unsigned size(const Json& value, unsigned lo, unsigned hi)
{
    const auto n = integral<unsigned>(value);
    if (n < lo || n > hi)
        throw std::invalid_argument("Host configuration integer out of range");
    return n;
}

inline Json::Object read(const std::string& path)
{
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path)))
        throw std::invalid_argument("Host configuration requires a regular file");
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::invalid_argument("Cannot open host configuration");
    // This small operator-authored local file is independent of sessions.
    constexpr std::size_t limit = 64 * 1024;
    std::array<char, 4096> chunk{};
    std::string source;
    while (input) {
        input.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const auto n = static_cast<std::size_t>(input.gcount());
        if (n > limit - source.size())
            throw std::invalid_argument("Host configuration too large");
        source.append(chunk.data(), n);
    }
    if (input.bad() || !input.eof())
        throw std::invalid_argument("Cannot read host configuration");
    auto result = as<Json::Object>(session::detail::Parser(source).parse(), "object");
    if (text(result.at("format")) != "grafite.host" ||
        integral<unsigned>(result.at("version")) != 1)
        throw std::invalid_argument("Unsupported host configuration format/version");
    result.erase("format");
    result.erase("version");
    return result;
}

inline Json::Object from_cli(int argc, char** argv)
{
    std::optional<std::string> path;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--host")
            throw std::invalid_argument("Expected --host=FILE");
        if (arg.starts_with("--host=")) {
            if (path || arg.size() == 7)
                throw std::invalid_argument("Duplicate or empty --host");
            path = arg.substr(7);
        }
    }
    return path ? read(*path) : Json::Object{};
}

inline void apply_common(ServiceOptions& o, Json::Object& object)
{
    const auto field = [&](const char* key, auto apply) {
        const auto it = object.find(key);
        if (it != object.end()) {
            apply(it->second);
            object.erase(it);
        }
    };
    field("backend", [&](const Json& v) { o.backend = text(v); });
    field("pcm", [&](const Json& v) { o.pcm = text(v); o.pcm_configured = true; });
    field("period_frames", [&](const Json& v) { o.period_frames = size(v, 16, 16384); });
    field("buffer_frames", [&](const Json& v) { o.buffer_frames = size(v, 32, 262144); });
    field("listen", [&](const Json& v) {
        if (std::holds_alternative<std::nullptr_t>(v.data)) o.listen.reset();
        else o.listen = size(v, 0, 65535);
    });
    field("output_protection", [&](const Json& v) {
        o.protect_output = as<bool>(v, "boolean");
    });
}

inline void require_empty(const Json::Object& object)
{
    if (!object.empty())
        throw std::invalid_argument("Unknown host configuration member: " +
                                    object.begin()->first);
}

struct MidiSelector {
    std::optional<std::int32_t> uid;
    std::optional<std::string> name;
    std::optional<unsigned> index;
};

inline MidiSelector selector(const Json& value)
{
    const auto& object = as<Json::Object>(value, "MIDI selector object");
    MidiSelector result;
    if (object.size() != 1)
        throw std::invalid_argument("MIDI selector requires exactly one of uid, name, index");
    if (object.count("uid")) {
        const auto uid = integral<std::int32_t>(object.at("uid"));
        if (!uid) throw std::invalid_argument("MIDI UID must be nonzero");
        result.uid = uid;
    } else if (object.count("name")) result.name = text(object.at("name"));
    else if (object.count("index"))
        result.index = integral<unsigned>(object.at("index"));
    else throw std::invalid_argument("Unknown MIDI selector");
    return result;
}

// One enumeration snapshot. UID (when available) and name must identify
// exactly one source; no implicit fallback to an unrelated device.
template<class Source>
unsigned resolve(const MidiSelector& select, const std::vector<Source>& sources)
{
    if (select.index) {
        if (*select.index >= sources.size())
            throw std::invalid_argument("MIDI source index unavailable");
        return *select.index;
    }
    if constexpr (!requires (const Source& source) { source.unique_id; }) {
        if (select.uid)
            throw std::invalid_argument("Persistent MIDI UID unavailable on this backend");
    }
    std::optional<unsigned> match;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        bool selected = select.name && *select.name == sources[i].name;
        if constexpr (requires { sources[i].unique_id; }) {
            if (select.uid) selected = sources[i].unique_id == select.uid;
        }
        if (!selected) continue;
        if (match) throw std::invalid_argument("Ambiguous MIDI source selector");
        match = static_cast<unsigned>(i);
    }
    if (!match) throw std::invalid_argument("MIDI source selector unavailable");
    return *match;
}

struct MidiBinding {
    std::string queue;
    MidiSelector source;
    bool merged;
};

inline std::vector<MidiBinding> bindings(const Json& value)
{
    const auto& array = as<Json::Array>(value, "MIDI bindings array");
    if (array.size() > 128)
        throw std::invalid_argument("Host MIDI binding limit");
    std::vector<MidiBinding> result;
    for (const auto& entry : array) {
        const auto& object = as<Json::Object>(entry, "MIDI binding object");
        if (object.size() != 3 || !object.count("queue") ||
            !object.count("source") || !object.count("mode"))
            throw std::invalid_argument("MIDI binding requires queue, source and mode");
        const auto mode = text(object.at("mode"));
        if (mode != "exclusive" && mode != "merged")
            throw std::invalid_argument("Invalid MIDI binding mode");
        result.push_back({text(object.at("queue")), selector(object.at("source")),
                          mode == "merged"});
    }
    return result;
}

} // namespace host_config
} // namespace grafite::app::service
