// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <charconv>
#include <cmath>
#include <initializer_list>
#include <stdexcept>
#include <string_view>

#include "../../src/common/bounded_json.hpp"
#include "../common/service/json.hpp"
#include "../common/service/local_http.hpp"
#include "session_control.hpp"
#include "session_service.hpp"
#include "session_v2_reads.hpp"

namespace grafite::daemon::v2 {

using app::service::HttpResponse;
using app::service::http_error;
using app::service::json_stream;
using app::service::json_string;
using grafite::detail::json::Json;
using grafite::detail::json::Number;

inline constexpr std::string_view protocol_version = "1.0";
inline constexpr grafite::detail::json::Limits json_limits{
    8192, 128, 64, 6, 128};

struct WireError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

template<class T>
const T& as(const Json& value)
{
    if (const auto* p = std::get_if<T>(&value.data)) return *p;
    throw WireError("invalid field type");
}

inline const Json& field(const Json::Object& object, const char* key)
{
    const auto it = object.find(key);
    if (it == object.end()) throw WireError("missing field");
    return it->second;
}

inline void exact(const Json::Object& object,
                  std::initializer_list<const char*> keys)
{
    if (object.size() != keys.size()) throw WireError("unexpected field");
    for (auto key : keys) (void)field(object, key);
}

inline const std::string& str(const Json::Object& object, const char* key)
{ return as<std::string>(field(object, key)); }

inline std::uint64_t decimal(const Json& value)
{
    const auto& text = as<std::string>(value);
    if (text.empty() || (text.size() > 1 && text.front() == '0'))
        throw WireError("invalid unsigned decimal");
    std::uint64_t n{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), n);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
        throw WireError("invalid unsigned decimal");
    return n;
}

inline std::uint64_t u64(const Json::Object& object, const char* key)
{ return decimal(field(object, key)); }

inline const std::string& generation(const Json::Object& object)
{
    const auto& g = str(object, "generation");
    if (g.size() != 32 || !std::all_of(g.begin(), g.end(), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        })) throw WireError("invalid generation");
    return g;
}

inline Schedule schedule(const Json& value)
{
    const auto& o = as<Json::Object>(value);
    exact(o, {"clock_epoch", "frame"});
    const auto& f = field(o, "frame");
    return {u64(o, "clock_epoch"), std::holds_alternative<std::nullptr_t>(f.data)
        ? std::nullopt : std::optional<std::uint64_t>{decimal(f)}};
}

inline double scalar(const Json& value)
{
    const auto& text = as<Number>(value).text;
    double n;
    try { n = app::service::real_number(text); }
    catch (const std::invalid_argument&) { throw WireError("invalid real"); }
    // Do not collapse a nonzero token that underflows to zero.
    if (n == 0 && text.substr(0, text.find_first_of("eE")).find_first_of(
            "123456789") != std::string::npos)
        throw WireError("real underflow");
    return n;
}

inline std::uint8_t byte(const Json& value)
{
    const auto& text = as<Number>(value).text;
    unsigned n{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), n);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || n > 255)
        throw WireError("invalid byte");
    return static_cast<std::uint8_t>(n);
}

inline Command command(const Json& value)
{
    const auto& o = as<Json::Object>(value);
    const auto& type = str(o, "type");
    if (type == "parameter") {
        exact(o, {"type", "graph", "input", "key", "value", "schedule"});
        return ParameterCommand{{str(o, "graph"), str(o, "input"), str(o, "key")},
            scalar(field(o, "value")), schedule(field(o, "schedule"))};
    }
    if (type == "midi") {
        exact(o, {"type", "queue", "bytes", "schedule"});
        const auto& bytes = as<Json::Array>(field(o, "bytes"));
        if (bytes.empty() || bytes.size() > 3) throw WireError("invalid MIDI size");
        MidiCommand c{str(o, "queue"), {}, bytes.size(), schedule(field(o, "schedule"))};
        for (std::size_t i = 0; i < bytes.size(); ++i) c.bytes[i] = byte(bytes[i]);
        return c;
    }
    if (type == "mute") {
        exact(o, {"type", "muted"});
        return MuteCommand{as<bool>(field(o, "muted"))};
    }
    if (type == "panic") {
        exact(o, {"type", "graph", "module"});
        return PanicCommand{str(o, "graph"), str(o, "module")};
    }
    if (type == "cancel") {
        exact(o, {"type", "queue"});
        return CancelCommand{str(o, "queue")};
    }
    throw WireError("unknown command type");
}

inline const char* error_name(ControlError error)
{
    switch (error) {
    case ControlError::unknown_parameter: return "unknown_parameter";
    case ControlError::parameter_out_of_range: return "parameter_out_of_range";
    case ControlError::invalid_midi: return "invalid_midi";
    case ControlError::queue_full: return "queue_full";
    case ControlError::out_of_order: return "out_of_order";
    case ControlError::clock_unavailable: return "clock_unavailable";
    case ControlError::timestamp_out_of_range: return "timestamp_out_of_range";
    case ControlError::native_midi_owned: return "native_midi_owned";
    case ControlError::unknown_or_non_midi_queue: return "unknown_or_non_midi_queue";
    case ControlError::unknown_graph: return "unknown_graph";
    case ControlError::unknown_module: return "unknown_module";
    case ControlError::unknown_queue: return "unknown_queue";
    case ControlError::emergency_unsupported: return "emergency_unsupported";
    case ControlError::emergency_id_exhausted: return "emergency_id_exhausted";
    case ControlError::mute_id_exhausted: return "mute_id_exhausted";
    case ControlError::stale_generation: return "stale_generation";
    case ControlError::stale_clock_epoch: return "stale_clock_epoch";
    case ControlError::schedule_too_early: return "schedule_too_early";
    case ControlError::schedule_beyond_horizon: return "schedule_beyond_horizon";
    case ControlError::malformed_command: return "malformed_command";
    case ControlError::unknown_stream: return "unknown_stream";
    case ControlError::stream_limit: return "stream_limit";
    case ControlError::stream_id_exhausted: return "stream_id_exhausted";
    case ControlError::invalid_sequence: return "invalid_sequence";
    case ControlError::sequence_gap: return "sequence_gap";
    case ControlError::sequence_conflict: return "sequence_conflict";
    case ControlError::outcome_expired: return "outcome_expired";
    case ControlError::admission_indeterminate: return "admission_indeterminate";
    case ControlError::stream_faulted: return "stream_faulted";
    }
    throw std::logic_error("Unknown control error");
}

// Only outer (not consumed) errors are HTTP errors here. Domain
// rejections are retained receipts with status 200; no client inference
// from an HTTP status about sequence consumption is necessary.
inline HttpResponse outer_error(ControlError error)
{
    using E = ControlError;
    unsigned status = 409;
    switch (error) {
    case E::malformed_command:
    case E::invalid_sequence: status = 400; break;
    case E::unknown_stream: status = 404; break;
    case E::stream_limit: status = 429; break;
    case E::stream_id_exhausted:
    case E::stream_faulted: status = 503; break;
    default: break;
    }
    return http_error(status, error_name(error));
}

inline HttpResponse capabilities(SessionControl& control)
{
    const auto c = control.admission_capabilities();
    const auto limits = control.retry_limits();
    const auto status = control.status();
    auto out = json_stream();
    out << "{\"protocol_version\":\"" << protocol_version
        << "\",\"http_api_version\":2,\"generation\":";
    json_string(out, c.generation);
    out << ",\"clock_epoch\":\"" << c.clock_epoch
        << "\",\"lead_frames\":\"" << c.lead_frames
        << "\",\"horizon_frames\":\"" << c.horizon_frames
        << "\",\"sample_rate\":" << status.sample_rate
        << ",\"max_block\":\"" << status.max_block
        << "\",\"clock_anchor_frame\":";
    if (status.frame) out << '"' << *status.frame << '"';
    else out << "null";
    out << ",\"retry\":{\"active_streams\":" << limits.active_streams
        << ",\"retained_outcomes\":" << limits.retained_outcomes
        << ",\"max_key_bytes\":" << limits.max_key_bytes
        << ",\"idle_timeout_ns\":\"" << limits.idle_timeout_ns
        << "\"},\"max_body_bytes\":" << json_limits.document_bytes
        << ",\"max_response_body_bytes\":" << response_budget
        << ",\"default_page_size\":" << default_page
        << ",\"max_page_size\":" << max_page
        << ",\"metadata_bytes\":" << metadata_budget
        << ",\"command_types\":[\"parameter\",\"midi\",\"mute\",\"panic\",\"cancel\"]"
        << ",\"scheduling\":[\"arrival\",\"absolute_frame\"]"
        << ",\"state_polling\":true,\"sequenced_retry\":true"
        << ",\"graceful_shutdown\":true}";
    return {200, out.str()};
}

inline HttpResponse receipt(const SequencedReceipt& r, std::string_view gen)
{
    auto out = json_stream();
    out << "{\"generation\":";
    json_string(out, gen);
    out << ",\"stream_id\":\"" << r.stream_id
        << "\",\"sequence\":\"" << r.sequence
        << "\",\"replayed\":" << r.replayed << ",\"outcome\":{";
    unsigned status = 202;
    if (const auto* t = std::get_if<TimedReceipt>(&r.outcome)) {
        out << "\"kind\":\"queued\",\"clock_epoch\":\"" << t->clock_epoch
            << "\",\"scheduled_frame\":\"" << t->scheduled_frame
            << "\",\"adjustment_frames\":\"" << t->adjustment_frames << '"';
    } else if (const auto* o = std::get_if<OperationReceipt>(&r.outcome)) {
        out << "\"kind\":\"operation\",\"request_id\":\"" << o->request_id << '"';
    } else {
        const auto e = std::get<ControlError>(r.outcome);
        status = 200;
        out << "\"kind\":\"" << (e == ControlError::admission_indeterminate
            ? "indeterminate" : "rejected") << "\",\"error\":";
        json_string(out, error_name(e));
    }
    out << "}}";
    return {status, out.str()};
}

inline HttpResponse request(SessionControl& control, std::string_view method,
                            std::string_view target, std::string_view body,
                            const ServiceDiagnostics& diagnostics, bool& shutdown)
{
    if (target == "/v2/capabilities")
        return method == "GET" ? capabilities(control)
                               : http_error(405, "method_not_allowed");
    if (!session_v2_body_route(target))
        return read_request(control, method, target, diagnostics);
    if (method != "POST") return http_error(405, "method_not_allowed");
    try {
        const auto tree = grafite::detail::json::Parser<WireError>(body, json_limits).parse();
        const auto& o = as<Json::Object>(tree);
        if (str(o, "protocol_version") != protocol_version)
            return http_error(409, "unsupported_protocol_version");
        const auto& gen = generation(o);
        if (target == "/v2/shutdown") {
            exact(o, {"protocol_version", "generation"});
            if (gen != control.admission_capabilities().generation)
                return http_error(409, "stale_generation");
            // Prepare the bounded response before making the lifecycle
            // transition. The existing loop drains it and then stops.
            HttpResponse response{202, "{\"stopping\":true}"};
            shutdown = true;
            return response;
        }
        if (target == "/v2/streams/open") {
            exact(o, {"protocol_version", "generation"});
            const auto result = control.open_stream(gen);
            if (const auto* e = std::get_if<ControlError>(&result)) return outer_error(*e);
            auto out = json_stream();
            out << "{\"generation\":";
            json_string(out, gen);
            out << ",\"stream_id\":\"" << std::get<StreamRegistration>(result).stream_id
                << "\",\"next_sequence\":\"1\"}";
            return {200, out.str()};
        }
        if (target == "/v2/streams/close") {
            exact(o, {"protocol_version", "generation", "stream_id"});
            const auto result = control.close_stream(gen, u64(o, "stream_id"));
            if (const auto* e = std::get_if<ControlError>(&result)) return outer_error(*e);
            return {200, "{\"closed\":true}"};
        }
        exact(o, {"protocol_version", "generation", "stream_id", "sequence", "command"});
        const SequencedCommand envelope{u64(o, "stream_id"), u64(o, "sequence"),
                                       {gen, command(field(o, "command"))}};
        const auto result = control.submit_sequenced(envelope);
        if (const auto* e = std::get_if<ControlError>(&result)) return outer_error(*e);
        return receipt(std::get<SequencedReceipt>(result), gen);
    } catch (const WireError&) {
        return http_error(400, "malformed_command");
    }
}

} // namespace grafite::daemon::v2
