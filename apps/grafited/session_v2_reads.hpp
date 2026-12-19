// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <ostream>
#include <stdexcept>
#include <streambuf>
#include <string_view>
#include <vector>

#include "session_control.hpp"
#include "../common/service/json.hpp"
#include "../common/service/http_response.hpp"
#include "../../src/common/bounded_json.hpp"

namespace grafite::daemon::v2 {

inline constexpr std::size_t default_page = 16, max_page = 64;
inline constexpr std::size_t response_budget = 60 * 1024;
inline constexpr std::size_t metadata_budget = 1024;
inline constexpr std::size_t item_budget = 16 * 1024;

struct ReadError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct ResponseLimit : std::runtime_error {
    ResponseLimit() : std::runtime_error("response limit") {}
};

// Never accumulate output beyond the explicit byte budget.
class BoundedBuffer final : public std::streambuf {
public:
    explicit BoundedBuffer(std::size_t limit) : limit_(limit) {}
    const std::string& data() const noexcept { return data_; }
protected:
    std::streamsize xsputn(const char* s, std::streamsize n) override
    {
        if (n < 0 || static_cast<std::size_t>(n) > limit_ - data_.size())
            throw ResponseLimit();
        data_.append(s, static_cast<std::size_t>(n));
        return n;
    }
    int_type overflow(int_type c) override
    {
        if (traits_type::eq_int_type(c, traits_type::eof()))
            return traits_type::not_eof(c);
        const char ch = traits_type::to_char_type(c);
        xsputn(&ch, 1);
        return c;
    }
private:
    std::size_t limit_;
    std::string data_;
};

class BoundedJson {
public:
    explicit BoundedJson(std::size_t limit) : buffer_(limit), out(&buffer_)
    {
        out.imbue(std::locale::classic());
        out.precision(17);
        out << std::boolalpha;
        out.exceptions(std::ios::badbit | std::ios::failbit);
    }
    const std::string& data() const noexcept { return buffer_.data(); }
private:
    BoundedBuffer buffer_;
public:
    std::ostream out;
};

inline void text(std::ostream& out, std::string_view s)
{
    if (!grafite::detail::json::valid_utf8(s)) throw ResponseLimit();
    app::service::json_string(out, s);
}

inline void metadata(std::ostream& out, std::string_view s, bool omitted)
{
    if (omitted) out << "null";
    else text(out, s);
}

inline void quoted(std::ostream& out, std::uint64_t n)
{ out << '"' << n << '"'; }

inline void optional_frame(std::ostream& out, std::optional<std::uint64_t> n)
{
    if (n) quoted(out, *n);
    else out << "null";
}

inline void finite(std::ostream& out, double n)
{
    if (!std::isfinite(n)) throw ResponseLimit();
    out << n;
}

inline void item(std::ostream& out, const GraphDescriptor& g)
{
    out << "{\"id\":"; text(out, g.id);
    out << ",\"label\":"; metadata(out, g.label, g.label_omitted);
    out << ",\"label_omitted\":" << g.label_omitted << '}';
}

inline void item(std::ostream& out, const DirectedBusDescriptor& d)
{
    const auto& b = d.bus;
    out << "{\"id\":"; text(out, b.id);
    out << ",\"graph\":"; text(out, b.graph);
    out << ",\"port\":"; text(out, b.port);
    out << ",\"direction\":\"" << (d.input ? "input" : "output")
        << "\",\"channels\":" << b.channels << '}';
}

inline void item(std::ostream& out, const ModuleDescriptor& m)
{
    out << "{\"id\":"; text(out, m.id);
    out << ",\"panic_supported\":" << m.panic_supported << '}';
}

inline const char* kind(QueueKind k)
{
    switch (k) {
    case QueueKind::raw_midi: return "raw_midi";
    case QueueKind::parameter: return "parameter";
    case QueueKind::mixed: return "mixed";
    case QueueKind::unclassified: return "unclassified";
    }
    throw std::logic_error("Unknown queue kind");
}

inline const char* source(QueueSource s)
{
    switch (s) {
    case QueueSource::service: return "service";
    case QueueSource::none: return "none";
    case QueueSource::native_midi: return "native_midi";
    case QueueSource::merged: return "merged";
    }
    throw std::logic_error("Unknown queue source");
}

inline void item(std::ostream& out, const QueueDescriptor& q)
{
    out << "{\"id\":"; text(out, q.id);
    out << ",\"graph\":"; text(out, q.graph);
    out << ",\"input\":"; text(out, q.input);
    out << ",\"capacity\":" << q.capacity << ",\"kind\":\"" << kind(q.kind)
        << "\",\"midi\":" << q.midi << ",\"parameter\":" << q.parameter
        << ",\"source\":\"" << source(q.source) << "\",\"native_indices\":[";
    bool first = true;
    for (auto index : q.native_indices) {
        if (!first) out << ',';
        first = false;
        out << index;
    }
    out << "],\"midi_writable\":" << q.midi_writable
        << ",\"cancel_supported\":" << q.cancel_supported << '}';
}

inline void item(std::ostream& out, const ScalarDescriptor& p)
{
    out << "{\"input\":"; text(out, p.input);
    out << ",\"key\":"; text(out, p.key);
    out << ",\"label\":"; metadata(out, p.label, p.label_omitted);
    out << ",\"unit\":"; metadata(out, p.unit, p.unit_omitted);
    out << ",\"label_omitted\":" << p.label_omitted
        << ",\"unit_omitted\":" << p.unit_omitted
        << ",\"minimum\":"; finite(out, p.minimum);
    out << ",\"maximum\":"; finite(out, p.maximum);
    out << ",\"default\":"; finite(out, p.default_value);
    out << ",\"requested\":"; finite(out, p.requested);
    out << ",\"applied\":";
    if (p.applied) finite(out, *p.applied);
    else out << "null";
    out << ",\"writable\":" << p.writable;
    if (!p.choices.empty()) {
        out << ",\"choices\":[";
        bool first = true;
        for (const auto& choice : p.choices) {
            if (!first) out << ',';
            first = false;
            out << "{\"value\":" << choice.value << ",\"key\":";
            text(out, choice.key);
            out << '}';
        }
        out << ']';
    }
    out << '}';
}

struct ReadQuery {
    std::string_view generation;
    ReadWindow window{0, default_page, metadata_budget};
    bool paging = false;
};

inline std::size_t query_number(std::string_view s)
{
    if (s.empty() || (s.size() > 1 && s.front() == '0'))
        throw ReadError("invalid number");
    std::size_t n{};
    const auto parsed = std::from_chars(s.data(), s.data() + s.size(), n);
    if (parsed.ec != std::errc{} || parsed.ptr != s.data() + s.size())
        throw ReadError("invalid number");
    return n;
}

inline ReadQuery query(std::string_view tail)
{
    ReadQuery q;
    bool gen = false, offset = false, limit = false;
    while (!tail.empty()) {
        const auto end = tail.find('&');
        const auto field = tail.substr(0, end);
        const auto eq = field.find('=');
        if (eq == field.npos) throw ReadError("invalid query");
        const auto key = field.substr(0, eq), value = field.substr(eq + 1);
        if (key == "generation" && !gen) {
            gen = true;
            if (value.size() != 32 || !std::all_of(value.begin(), value.end(), [](char c) {
                    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                })) throw ReadError("invalid generation");
            q.generation = value;
        } else if (key == "offset" && !offset) {
            offset = true; q.window.offset = query_number(value);
        } else if (key == "limit" && !limit) {
            limit = true; q.window.limit = query_number(value);
        } else throw ReadError("unknown or duplicate query");
        if (end == tail.npos) break;
        tail.remove_prefix(end + 1);
        if (tail.empty()) throw ReadError("empty query field");
    }
    if (!gen || q.window.limit == 0 || q.window.limit > max_page)
        throw ReadError("missing generation or invalid limit");
    q.paging = offset || limit;
    return q;
}

inline std::vector<std::string_view> path_parts(std::string_view path)
{
    std::vector<std::string_view> parts;
    do {
        const auto end = path.find('/');
        parts.push_back(path.substr(0, end));
        if (end == path.npos) break;
        path.remove_prefix(end + 1);
    } while (true);
    return parts;
}

inline std::string key(std::string_view value)
{
    if (!session::valid_key(value)) throw ReadError("invalid key");
    return std::string(value);
}

using app::service::HttpResponse;
using app::service::http_error;

inline void prefix(std::ostream& out, std::string_view gen)
{
    out << "{\"generation\":"; text(out, gen);
}

template<class T, class Extra>
HttpResponse page(std::string_view gen, ReadWindow w, std::size_t total,
                  const std::vector<T>& items, Extra extra)
{
    if (w.offset > total) return http_error(400, "invalid_offset");
    BoundedJson json(response_budget);
    auto& out = json.out;
    prefix(out, gen);
    out << ",\"offset\":" << w.offset << ",\"total\":" << total;
    extra(out);
    out << ",\"items\":[";
    std::size_t count = 0;
    for (const auto& v : items) {
        BoundedJson encoded(item_budget);
        item(encoded.out, v);
        // Reserve closing syntax and next offset before appending each item.
        constexpr std::size_t trailer = 64;
        if (encoded.data().size() + (count ? 1 : 0) + trailer >
            response_budget - json.data().size()) {
            if (!count) throw ResponseLimit();
            break;
        }
        if (count++) out << ',';
        out << encoded.data();
    }
    out << "],\"next_offset\":";
    if (w.offset + count < total) out << w.offset + count;
    else out << "null";
    out << '}';
    return {200, json.data()};
}

template<class T>
HttpResponse page(std::string_view gen, ReadWindow w, const ResourcePage<T>& p)
{
    return page(gen, w, p.total, p.items, [](std::ostream&) {});
}

inline HttpResponse emergency(std::string_view gen, const EmergencyState& s)
{
    BoundedJson json(response_budget);
    auto& out = json.out;
    prefix(out, gen);
    out << ",\"request_id\":"; quoted(out, s.request_id);
    out << ",\"completed_id\":"; quoted(out, s.completed_id);
    out << ",\"batches\":"; quoted(out, s.batches);
    out << ",\"discarded_events\":"; quoted(out, s.discarded_events);
    out << ",\"pending\":" << s.pending() << '}';
    return {200, json.data()};
}

// Map typed read errors without the legacy v1 error aliases.
inline HttpResponse read_error(ControlError e)
{
    switch (e) {
    case ControlError::unknown_graph: return http_error(404, "unknown_graph");
    case ControlError::unknown_module: return http_error(404, "unknown_module");
    case ControlError::unknown_queue: return http_error(404, "unknown_queue");
    case ControlError::emergency_unsupported: return http_error(409, "emergency_unsupported");
    default: throw std::logic_error("Unexpected read error");
    }
}

// Adapter-owned observations; never expose LocalHttp or backend objects
// to the transport-neutral control facade.
struct ServiceDiagnostics {
    std::string_view backend;
    std::uint64_t accept_errors, resource_backoffs, configure_errors;
    std::uint64_t idle_evictions, header_timeouts, response_timeouts;
};

inline HttpResponse read_request(SessionControl& control, std::string_view method,
                                 std::string_view target,
                                 const ServiceDiagnostics& diagnostics)
{
    try {
        const auto mark = target.find('?');
        const auto path = target.substr(0, mark);
        const auto p = path_parts(path);
        const bool modules = p.size() == 5 && p[2] == "graphs" && p[4] == "modules";
        const bool parameters = p.size() == 5 && p[2] == "graphs" && p[4] == "parameters";
        const bool panic = p.size() == 7 && p[2] == "graphs" &&
                           p[4] == "modules" && p[6] == "panic";
        const bool cancel = p.size() == 5 && p[2] == "queues" && p[4] == "cancel";
        const bool paged = path == "/v2/graphs" || path == "/v2/buses" ||
                           path == "/v2/queues" || modules || parameters;
        if (!paged && !panic && !cancel && path != "/v2/status" && path != "/v2/session")
            return http_error(404, "unknown_endpoint");
        if (method != "GET") return http_error(405, "method_not_allowed");
        if (mark == target.npos) throw ReadError("missing query");
        const auto q = query(target.substr(mark + 1));
        const auto c = control.admission_capabilities();
        if (q.generation != c.generation) return http_error(409, "stale_generation");
        if (!paged && q.paging) throw ReadError("unexpected paging");
        const auto w = q.window;
        if (path == "/v2/graphs") return page(c.generation, w, control.graph_page(w));
        if (path == "/v2/buses") return page(c.generation, w, control.bus_page(w));
        if (path == "/v2/queues") return page(c.generation, w, control.queue_page(w));
        if (modules) {
            const auto result = control.module_page(key(p[3]), w);
            if (const auto* e = std::get_if<ControlError>(&result)) return read_error(*e);
            return page(c.generation, w, std::get<ResourcePage<ModuleDescriptor>>(result));
        }
        if (parameters) {
            const auto result = control.parameters(key(p[3]), w);
            if (const auto* e = std::get_if<ControlError>(&result)) return read_error(*e);
            const auto& params = std::get<GraphParameters>(result);
            return page(c.generation, w, params.total, params.parameters,
                [&](std::ostream& out) {
                    out << ",\"applied_sequence\":"; quoted(out, params.applied_sequence);
                    out << ",\"applied_frame_end\":";
                    optional_frame(out, params.applied_frame_end);
                });
        }
        if (panic || cancel) {
            const auto result = panic ? control.panic_state(key(p[3]), key(p[5]))
                                      : control.cancel_state(key(p[3]));
            if (const auto* e = std::get_if<ControlError>(&result)) return read_error(*e);
            return emergency(c.generation, std::get<EmergencyState>(result));
        }
        BoundedJson json(response_budget);
        auto& out = json.out;
        prefix(out, c.generation);
        if (path == "/v2/session") {
            const auto s = control.session_identity(w);
            out << ",\"id\":"; text(out, s.id);
            out << ",\"label\":"; metadata(out, s.label, s.label_omitted);
            out << ",\"label_omitted\":" << s.label_omitted
                << ",\"schema_version\":" << s.schema_version;
        } else {
            const auto s = control.status();
            out << ",\"running\":true,\"mode\":\"session\",\"backend\":";
            text(out, diagnostics.backend);
            out << ",\"http\":{\"accept_errors\":"; quoted(out, diagnostics.accept_errors);
            out << ",\"resource_backoffs\":"; quoted(out, diagnostics.resource_backoffs);
            out << ",\"configure_errors\":"; quoted(out, diagnostics.configure_errors);
            out << ",\"idle_evictions\":"; quoted(out, diagnostics.idle_evictions);
            out << ",\"header_timeouts\":"; quoted(out, diagnostics.header_timeouts);
            out << ",\"response_timeouts\":"; quoted(out, diagnostics.response_timeouts);
            out << "},\"sample_rate\":"; finite(out, s.sample_rate);
            out << ",\"max_block\":"; quoted(out, s.max_block);
            out << ",\"graph_count\":" << s.graph_count
                << ",\"clock_epoch\":"; quoted(out, c.clock_epoch);
            out << ",\"clock_anchor_frame\":"; optional_frame(out, s.frame);
            out << ",\"host_mute\":{\"request_id\":"; quoted(out, s.mute.request_id);
            out << ",\"completed_id\":"; quoted(out, s.mute.completed_id);
            out << ",\"requested_muted\":" << s.mute.requested_muted
                << ",\"completed_muted\":" << s.mute.completed_muted
                << ",\"pending\":" << s.mute.pending() << '}';
        }
        out << '}';
        return {200, json.data()};
    } catch (const ReadError&) {
        return http_error(400, "invalid_query");
    } catch (const ResponseLimit&) {
        return http_error(500, "response_too_large");
    }
}

} // namespace grafite::daemon::v2
