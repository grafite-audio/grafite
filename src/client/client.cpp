// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#include <grafite/client/client.hpp>
#include "transport.hpp"
#include "../common/bounded_json.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <locale>
#include <sstream>
#include <type_traits>
#include <utility>

namespace grafite::client {
namespace {
using grafite::detail::json::Json;
using grafite::detail::json::Number;
using Object = Json::Object;
using Array = Json::Array;

[[noreturn]] void invalid() { throw ProtocolError("invalid control response"); }

template<class T> const T& as(const Json& j)
{
    if (const auto* p = std::get_if<T>(&j.data)) return *p;
    invalid();
}
const Json& field(const Object& o, const char* k)
{
    const auto p = o.find(k);
    if (p == o.end()) invalid();
    return p->second;
}
void exact(const Object& o, std::initializer_list<const char*> keys)
{
    if (o.size() != keys.size()) invalid();
    for (auto k : keys) (void)field(o, k);
}
const std::string& str(const Object& o, const char* k) { return as<std::string>(field(o, k)); }
bool boolean(const Object& o, const char* k) { return as<bool>(field(o, k)); }
bool null(const Json& j) { return std::holds_alternative<std::nullptr_t>(j.data); }

std::uint64_t decimal(std::string_view s)
{
    if (s.empty() || (s.size() > 1 && s.front() == '0')) invalid();
    std::uint64_t n = 0;
    const auto p = std::from_chars(s.data(), s.data() + s.size(), n);
    if (p.ec != std::errc{} || p.ptr != s.data() + s.size()) invalid();
    return n;
}
std::uint64_t u64(const Object& o, const char* k) { return decimal(str(o, k)); }
std::size_t small(const Json& j, std::size_t max)
{
    const auto n = decimal(as<Number>(j).text);
    if (n > max) invalid();
    return static_cast<std::size_t>(n);
}
std::size_t small(const Object& o, const char* k, std::size_t max)
{ return small(field(o, k), max); }
std::optional<std::uint64_t> opt_u64(const Object& o, const char* k)
{
    const auto& j = field(o, k);
    if (null(j)) return std::nullopt;
    return decimal(as<std::string>(j));
}
double real(const Json& j)
{
    const auto& s = as<Number>(j).text;
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    double x = 0;
    in >> std::noskipws >> x;
    if (!in || !in.eof() || !std::isfinite(x)) invalid();
    return x;
}
double real(const Object& o, const char* k) { return real(field(o, k)); }
std::optional<double> opt_real(const Object& o, const char* k)
{
    const auto& j = field(o, k);
    return null(j) ? std::nullopt : std::optional<double>(real(j));
}

bool alpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool valid_key(std::string_view s)
{
    return !s.empty() && s.size() <= 128 && (alpha(s.front()) || s.front() == '_') &&
        std::all_of(s.begin(), s.end(), [](char c) {
            return alpha(c) || digit(c) || c == '_' || c == '-' || c == '.';
        });
}
const std::string& key(const std::string& s)
{
    if (!valid_key(s)) throw std::invalid_argument("invalid symbolic key");
    return s;
}
std::string read_key(const Object& o, const char* k)
{
    const auto& s = str(o, k);
    if (!valid_key(s)) invalid();
    return s;
}
bool generation(std::string_view s)
{
    return s.size() == 32 && std::all_of(s.begin(), s.end(), [](char c) {
        return digit(c) || (c >= 'a' && c <= 'f');
    });
}
bool error_code(std::string_view s)
{
    return !s.empty() && s.size() <= 128 && s.front() >= 'a' && s.front() <= 'z' &&
        std::all_of(s.begin(), s.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || digit(c) || c == '_';
        });
}
std::optional<std::string> metadata(const Object& o, const char* k, const char* flag)
{
    const auto& j = field(o, k);
    const bool omitted = boolean(o, flag);
    if (null(j)) {
        if (!omitted) invalid();
        return std::nullopt;
    }
    const auto& s = as<std::string>(j);
    if (omitted || s.size() > 1024) invalid();
    return s;
}
std::vector<std::string> strings(const Object& o, const char* k)
{
    const auto& a = as<Array>(field(o, k));
    if (a.size() > 64) invalid();
    std::vector<std::string> out;
    for (const auto& j : a) out.push_back(as<std::string>(j));
    return out;
}

struct Reply { unsigned status; Object data; };
Reply request(const detail::Transport& transport, std::string_view method,
              std::string_view path, std::string_view body = {})
{
    auto r = transport.request(method, path, body);
    auto j = grafite::detail::json::Parser<ProtocolError>(
        r.body, {61440, 1024, 16384, 12, 128}).parse();
    auto* o = std::get_if<Object>(&j.data);
    if (!o) invalid();
    if (r.status >= 400) {
        exact(*o, {"error"});
        const auto& e = str(*o, "error");
        if (!error_code(e)) invalid();
        throw RemoteError(r.status, e);
    }
    if (r.status != 200 && r.status != 202) invalid();
    return {r.status, std::move(*o)};
}
Capabilities negotiate(const detail::Transport& t)
{
    const auto r = request(t, "GET", "/v2/capabilities");
    const auto& o = r.data;
    const auto& g = str(o, "generation");
    if (r.status != 200 || str(o, "protocol_version") != "1.0" ||
        small(o, "http_api_version", 2) != 2 || !generation(g)) invalid();
    const auto& retry = as<Object>(field(o, "retry"));
    Capabilities c{g, u64(o, "clock_epoch"), u64(o, "lead_frames"),
        u64(o, "horizon_frames"), u64(o, "max_block"), real(o, "sample_rate"),
        opt_u64(o, "clock_anchor_frame"), small(retry, "active_streams", 32),
        small(retry, "retained_outcomes", 64), small(retry, "max_key_bytes", 128),
        u64(retry, "idle_timeout_ns"), small(o, "max_body_bytes", 8192),
        small(o, "max_response_body_bytes", 61440), small(o, "default_page_size", 64),
        small(o, "max_page_size", 64), small(o, "metadata_bytes", 1024),
        strings(o, "command_types"), strings(o, "scheduling"),
        boolean(o, "state_polling"), boolean(o, "sequenced_retry"),
        boolean(o, "graceful_shutdown")};
    if (!c.clock_epoch || !c.max_block || c.sample_rate <= 0 ||
        c.lead_frames > c.horizon_frames || !c.state_polling || !c.sequenced_retry ||
        !c.graceful_shutdown || !c.active_streams || !c.retained_outcomes ||
        c.max_key_bytes != 128 || c.max_body_bytes != 8192 ||
        c.max_response_body_bytes != 61440 || c.max_page_size != 64 ||
        c.default_page_size != 16 || c.metadata_bytes != 1024 ||
        c.command_types != std::vector<std::string>{"parameter","midi","mute","panic","cancel"} ||
        c.scheduling != std::vector<std::string>{"arrival","absolute_frame"}) invalid();
    return c;
}

std::string quote(std::string_view s)
{
    // Only validated symbolic keys, generation, or canonical decimal strings
    // enter command encoding; none can contain quotes or escape characters.
    return "\"" + std::string(s) + "\"";
}
std::string number(std::uint64_t n) { return quote(std::to_string(n)); }
std::string schedule(const Schedule& s)
{
    return "{\"clock_epoch\":" + number(s.clock_epoch) + ",\"frame\":" +
        (s.frame ? number(*s.frame) : "null") + "}";
}
std::string encode(const Command& command)
{
    return std::visit([](const auto& c) -> std::string {
        using T = std::decay_t<decltype(c)>;
        if constexpr (std::is_same_v<T, Parameter>) {
            if (!std::isfinite(c.value)) throw std::invalid_argument("nonfinite parameter");
            std::ostringstream out;
            out.imbue(std::locale::classic());
            out.precision(std::numeric_limits<double>::max_digits10);
            out << c.value;
            return "{\"type\":\"parameter\",\"graph\":" + quote(key(c.graph)) +
                ",\"input\":" + quote(key(c.input)) + ",\"key\":" + quote(key(c.key)) +
                ",\"value\":" + out.str() + ",\"schedule\":" + schedule(c.schedule) + "}";
        } else if constexpr (std::is_same_v<T, Midi>) {
            if (c.bytes.empty() || c.bytes.size() > 3)
                throw std::invalid_argument("invalid MIDI length");
            std::string bytes = "[";
            for (auto b : c.bytes) {
                if (bytes.size() > 1) bytes += ',';
                bytes += std::to_string(b);
            }
            return "{\"type\":\"midi\",\"queue\":" + quote(key(c.queue)) +
                ",\"bytes\":" + bytes + "],\"schedule\":" + schedule(c.schedule) + "}";
        } else if constexpr (std::is_same_v<T, Mute>) {
            return std::string("{\"type\":\"mute\",\"muted\":") + (c.muted ? "true}" : "false}");
        } else if constexpr (std::is_same_v<T, Panic>) {
            return "{\"type\":\"panic\",\"graph\":" + quote(key(c.graph)) +
                ",\"module\":" + quote(key(c.module)) + "}";
        } else {
            return "{\"type\":\"cancel\",\"queue\":" + quote(key(c.queue)) + "}";
        }
    }, command);
}
std::optional<Schedule> timing(const Command& command)
{
    return std::visit([](const auto& c) -> std::optional<Schedule> {
        using T = std::decay_t<decltype(c)>;
        if constexpr (std::is_same_v<T, Parameter> || std::is_same_v<T, Midi>)
            return c.schedule;
        else return std::nullopt;
    }, command);
}
Receipt receipt(const Reply& r, const std::string& gen, std::uint64_t sid,
                std::uint64_t seq, bool retry, const std::optional<Schedule>& timed)
{
    const auto& o = r.data;
    exact(o, {"generation","stream_id","sequence","replayed","outcome"});
    const bool replayed = boolean(o, "replayed");
    if (str(o, "generation") != gen || u64(o, "stream_id") != sid ||
        u64(o, "sequence") != seq || (!retry && replayed)) invalid();
    const auto& result = as<Object>(field(o, "outcome"));
    const auto& kind = str(result, "kind");
    Outcome outcome;
    if (kind == "queued" && r.status == 202 && timed) {
        exact(result, {"kind","clock_epoch","scheduled_frame","adjustment_frames"});
        Queued q{u64(result,"clock_epoch"), u64(result,"scheduled_frame"),
                 u64(result,"adjustment_frames")};
        if (q.clock_epoch != timed->clock_epoch || (timed->frame &&
            (q.scheduled_frame != *timed->frame || q.adjustment_frames))) invalid();
        outcome = q;
    } else if (kind == "operation" && r.status == 202 && !timed) {
        exact(result, {"kind","request_id"});
        outcome = Operation{u64(result, "request_id")};
    } else if ((kind == "rejected" || kind == "indeterminate") && r.status == 200) {
        exact(result, {"kind","error"});
        const auto& e = str(result, "error");
        if (!error_code(e) || (kind == "indeterminate") != (e == "admission_indeterminate"))
            invalid();
        if (kind == "indeterminate") outcome = Indeterminate{e};
        else outcome = Rejected{e};
    } else invalid();
    return {gen, sid, seq, replayed, std::move(outcome)};
}
} // namespace

namespace detail {
struct Connection {
    Transport transport;
    Capabilities caps;
    Connection(unsigned port, std::string token, std::chrono::milliseconds timeout)
        : transport(port, std::move(token), timeout), caps(negotiate(transport)) {}
    std::string envelope(std::string_view fields = {}) const
    {
        return "{\"protocol_version\":\"1.0\",\"generation\":" + quote(caps.generation) +
            std::string(fields) + "}";
    }
    Object read(std::string path, std::string_view query = {}) const
    {
        auto r = request(transport, "GET", "/v2/" + path +
            "?generation=" + caps.generation + std::string(query));
        if (r.status != 200 || str(r.data, "generation") != caps.generation) invalid();
        return std::move(r.data);
    }
};
struct StreamState {
    std::shared_ptr<const Connection> connection;
    std::uint64_t id, next = 1;
    std::string pending;
    std::optional<Schedule> timed;
    bool faulted = false, closed = false;
};
} // namespace detail

namespace {
std::string window(std::size_t offset, std::size_t limit)
{
    if (!limit || limit > 64) throw std::invalid_argument("invalid page limit");
    return "&offset=" + std::to_string(offset) + "&limit=" + std::to_string(limit);
}
template<class T, class Decode>
Page<T> page(const Object& o, std::size_t offset, std::size_t limit,
             std::size_t maximum, Decode decode)
{
    Page<T> p{str(o,"generation"), small(o,"offset",maximum),
              small(o,"total",maximum), {}, std::nullopt};
    const auto& a = as<Array>(field(o,"items"));
    if (p.offset != offset || p.offset > p.total || a.size() > limit ||
        a.size() > p.total - p.offset) invalid();
    const auto next = p.offset + a.size();
    const auto& n = field(o, "next_offset");
    if (null(n)) {
        if (next != p.total) invalid();
    } else {
        p.next_offset = small(n, maximum);
        if (a.empty() || *p.next_offset != next || next >= p.total) invalid();
    }
    p.items.reserve(a.size());
    for (const auto& j : a) p.items.push_back(decode(as<Object>(j)));
    return p;
}
EmergencyState emergency(const Object& o)
{
    return {str(o,"generation"),u64(o,"request_id"),u64(o,"completed_id"),
            u64(o,"batches"),u64(o,"discarded_events"),boolean(o,"pending")};
}
} // namespace

RemoteError::RemoteError(unsigned status, std::string code)
    : ClientError("HTTP " + std::to_string(status) + ": " + code),
      status_(status), code_(std::move(code)) {}

Client::Client(unsigned port, std::string token, std::chrono::milliseconds timeout)
    : connection_(std::make_shared<const detail::Connection>(port, std::move(token), timeout)) {}
const Capabilities& Client::capabilities() const noexcept { return connection_->caps; }
Schedule Client::arrival() const noexcept { return {capabilities().clock_epoch, std::nullopt}; }
Schedule Client::at_frame(std::uint64_t f) const noexcept { return {capabilities().clock_epoch,f}; }
Status Client::status() const
{
    const auto o = connection_->read("status");
    if (!boolean(o,"running") || str(o,"mode") != "session") invalid();
    const auto& m = as<Object>(field(o,"host_mute"));
    const auto& h = as<Object>(field(o,"http"));
    return {str(o,"generation"),str(o,"backend"),real(o,"sample_rate"),
        u64(o,"max_block"),u64(o,"clock_epoch"),small(o,"graph_count",32),
        opt_u64(o,"clock_anchor_frame"),
        {u64(m,"request_id"),u64(m,"completed_id"),boolean(m,"requested_muted"),
         boolean(m,"completed_muted"),boolean(m,"pending")},
        {u64(h,"accept_errors"),u64(h,"resource_backoffs"),u64(h,"configure_errors"),
         u64(h,"idle_evictions"),u64(h,"header_timeouts"),u64(h,"response_timeouts")}};
}
SessionIdentity Client::session() const
{
    const auto o = connection_->read("session");
    return {str(o,"generation"),read_key(o,"id"),metadata(o,"label","label_omitted"),
        small(o,"schema_version",std::numeric_limits<std::size_t>::max())};
}
Page<Graph> Client::graphs(std::size_t offset, std::size_t limit) const
{
    return page<Graph>(connection_->read("graphs",window(offset,limit)),offset,limit,32,
        [](const Object& o) { return Graph{read_key(o,"id"),metadata(o,"label","label_omitted")}; });
}
Page<Bus> Client::buses(std::size_t offset, std::size_t limit) const
{
    return page<Bus>(connection_->read("buses",window(offset,limit)),offset,limit,64,
        [](const Object& o) {
            const auto& d = str(o,"direction");
            if (d != "input" && d != "output") invalid();
            return Bus{read_key(o,"id"),read_key(o,"graph"),read_key(o,"port"),d,
                       small(o,"channels",32)};
        });
}
Page<Queue> Client::queues(std::size_t offset, std::size_t limit) const
{
    return page<Queue>(connection_->read("queues",window(offset,limit)),offset,limit,128,
        [](const Object& o) {
            Queue q{read_key(o,"id"),read_key(o,"graph"),read_key(o,"input"),
                str(o,"kind"),str(o,"source"),small(o,"capacity",16384),
                boolean(o,"midi"),boolean(o,"parameter"),boolean(o,"midi_writable"),
                boolean(o,"cancel_supported"),{}};
            if (q.kind != "raw_midi" && q.kind != "parameter" &&
                q.kind != "mixed" && q.kind != "unclassified") invalid();
            if (q.source != "service" && q.source != "none" &&
                q.source != "native_midi" && q.source != "merged") invalid();
            for (const auto& n : as<Array>(field(o,"native_indices")))
                q.native_indices.push_back(static_cast<unsigned>(
                    small(n,std::numeric_limits<unsigned>::max())));
            return q;
        });
}
Page<Module> Client::modules(const std::string& graph, std::size_t offset, std::size_t limit) const
{
    return page<Module>(connection_->read("graphs/"+key(graph)+"/modules",window(offset,limit)),
        offset,limit,256,[](const Object& o) {
            return Module{read_key(o,"id"),boolean(o,"panic_supported")};
        });
}
ParameterPage Client::parameters(const std::string& graph, std::size_t offset,
                                 std::size_t limit) const
{
    const auto o = connection_->read("graphs/"+key(graph)+"/parameters",window(offset,limit));
    return {page<Scalar>(o,offset,limit,2048,[](const Object& s) {
        Scalar result{read_key(s,"input"),read_key(s,"key"),metadata(s,"label","label_omitted"),
            metadata(s,"unit","unit_omitted"),real(s,"minimum"),real(s,"maximum"),
            real(s,"default"),real(s,"requested"),opt_real(s,"applied"),boolean(s,"writable")};
        if (const auto it = s.find("choices"); it != s.end()) {
            const auto& items = as<Array>(it->second);
            if (items.size() < 2 || items.size() > 32) invalid();
            for (const auto& item : items) {
                const auto& c = as<Object>(item);
                exact(c, {"value", "key"});
                const auto& number = as<Number>(field(c,"value")).text;
                std::int32_t value{};
                const auto parsed = std::from_chars(
                    number.data(), number.data() + number.size(), value);
                auto name = read_key(c,"key");
                if (parsed.ec != std::errc{} ||
                    parsed.ptr != number.data() + number.size() ||
                    name.size() > 64 ||
                    (!result.choices.empty() && result.choices.back().value >= value) ||
                    std::any_of(result.choices.begin(), result.choices.end(),
                        [&](const auto& old) { return old.key == name; })) invalid();
                result.choices.push_back({value, std::move(name)});
            }
            const auto accepts = [&](double value) {
                return std::any_of(result.choices.begin(), result.choices.end(),
                    [&](const auto& c) { return c.value == value; });
            };
            if (result.minimum != result.choices.front().value ||
                result.maximum != result.choices.back().value ||
                !accepts(result.default_value) || !accepts(result.requested) ||
                (result.applied && !accepts(*result.applied))) invalid();
        }
        return result;
    }),u64(o,"applied_sequence"),opt_u64(o,"applied_frame_end")};
}
EmergencyState Client::panic_state(const std::string& graph, const std::string& module) const
{ return emergency(connection_->read("graphs/"+key(graph)+"/modules/"+key(module)+"/panic")); }
EmergencyState Client::cancel_state(const std::string& queue) const
{ return emergency(connection_->read("queues/"+key(queue)+"/cancel")); }

CommandStream Client::open_stream() const
{
    const auto r = request(connection_->transport,"POST","/v2/streams/open",connection_->envelope());
    exact(r.data,{"generation","stream_id","next_sequence"});
    const auto id = u64(r.data,"stream_id");
    if (r.status != 200 || str(r.data,"generation") != capabilities().generation ||
        !id || str(r.data,"next_sequence") != "1") invalid();
    return CommandStream(connection_,id);
}
void Client::shutdown() const
{
    const auto r = request(connection_->transport,"POST","/v2/shutdown",connection_->envelope());
    exact(r.data,{"stopping"});
    if (r.status != 202 || !boolean(r.data,"stopping")) invalid();
}

CommandStream::CommandStream(std::shared_ptr<const detail::Connection> c, std::uint64_t id)
    : state_(std::make_unique<detail::StreamState>(
        detail::StreamState{std::move(c),id,1,{},std::nullopt,false,false})) {}
CommandStream::~CommandStream() = default;
CommandStream::CommandStream(CommandStream&&) noexcept = default;
detail::StreamState& CommandStream::state() const
{
    if (!state_) throw ClientError("moved-from stream");
    return *state_;
}
std::uint64_t CommandStream::stream_id() const { return state().id; }
bool CommandStream::pending() const { return !state().pending.empty(); }
bool CommandStream::faulted() const { return state().faulted; }
Receipt CommandStream::submit(const Command& c)
{
    auto& s = state();
    if (s.closed || s.faulted || pending()) throw ClientError("stream cannot submit");
    s.pending = s.connection->envelope(",\"stream_id\":" + number(s.id) +
        ",\"sequence\":" + number(s.next) + ",\"command\":" + encode(c));
    s.timed = timing(c);
    return send(false);
}
Receipt CommandStream::retry()
{
    auto& s = state();
    if (s.closed || s.faulted || !pending()) throw ClientError("no retryable command");
    return send(true);
}
Receipt CommandStream::send(bool retrying)
{
    auto& s = state();
    try {
        const auto r = request(s.connection->transport,"POST","/v2/commands",s.pending);
        auto result = receipt(r,s.connection->caps.generation,s.id,s.next,retrying,s.timed);
        s.pending.clear();
        s.timed.reset();
        if (std::holds_alternative<Indeterminate>(result.outcome) ||
            s.next == std::numeric_limits<std::uint64_t>::max()) s.faulted = true;
        else ++s.next;
        return result;
    } catch (const RemoteError& e) {
        if (!retrying && ((e.status() == 400 && (e.code() == "malformed_command" ||
             e.code() == "invalid_sequence")) ||
             (e.status() == 409 && e.code() == "unsupported_protocol_version"))) {
            s.pending.clear();
            s.timed.reset();
        } else s.faulted = true;
        throw;
    } catch (const TransportError&) {
        throw UncertainSubmission("no trustworthy receipt; exact retry only");
    } catch (const ProtocolError&) {
        throw UncertainSubmission("no trustworthy receipt; exact retry only");
    }
}
void CommandStream::close()
{
    auto& s = state();
    if (s.closed) return;
    if (pending()) throw ClientError("pending outcome; retry or abandon explicitly");
    s.closed = true;
    const auto r = request(s.connection->transport,"POST","/v2/streams/close",
        s.connection->envelope(",\"stream_id\":" + number(s.id)));
    exact(r.data,{"closed"});
    if (r.status != 200 || !boolean(r.data,"closed")) invalid();
}
void CommandStream::abandon() noexcept
{
    if (state_) {
        state_->closed = true;
        state_->pending.clear();
        state_->timed.reset();
    }
}
} // namespace grafite::client
