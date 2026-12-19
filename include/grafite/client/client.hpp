// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace grafite::client {

// Experimental synchronous API. Never call from an audio callback.
// One caller owns each stream. No implicit network operations on destruction.
class ClientError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
class TransportError : public ClientError {
public:
    using ClientError::ClientError;
};
class ProtocolError : public ClientError {
public:
    using ClientError::ClientError;
};
class UncertainSubmission : public ClientError {
public:
    using ClientError::ClientError;
};
class RemoteError : public ClientError {
public:
    RemoteError(unsigned status, std::string code);
    unsigned status() const noexcept { return status_; }
    const std::string& code() const noexcept { return code_; }
private:
    unsigned status_;
    std::string code_;
};

struct Schedule {
    std::uint64_t clock_epoch;
    std::optional<std::uint64_t> frame;
};
struct Parameter {
    std::string graph, input, key;
    double value;
    Schedule schedule;
};
struct Midi {
    std::string queue;
    std::vector<std::uint8_t> bytes;
    Schedule schedule;
};
struct Mute { bool muted; };
struct Panic { std::string graph, module; };
struct Cancel { std::string queue; };
using Command = std::variant<Parameter, Midi, Mute, Panic, Cancel>;

struct Queued {
    std::uint64_t clock_epoch, scheduled_frame, adjustment_frames;
};
struct Operation { std::uint64_t request_id; };
struct Rejected { std::string error; };
struct Indeterminate { std::string error; };
using Outcome = std::variant<Queued, Operation, Rejected, Indeterminate>;
struct Receipt {
    std::string generation;
    std::uint64_t stream_id, sequence;
    bool replayed;
    Outcome outcome;
};

struct Capabilities {
    std::string generation;
    std::uint64_t clock_epoch, lead_frames, horizon_frames, max_block;
    double sample_rate;
    std::optional<std::uint64_t> clock_anchor_frame;
    std::size_t active_streams, retained_outcomes, max_key_bytes;
    std::uint64_t idle_timeout_ns;
    std::size_t max_body_bytes, max_response_body_bytes;
    std::size_t default_page_size, max_page_size, metadata_bytes;
    std::vector<std::string> command_types, scheduling;
    bool state_polling, sequenced_retry, graceful_shutdown;
};
struct MuteState {
    std::uint64_t request_id, completed_id;
    bool requested_muted, completed_muted, pending;
};
struct HttpDiagnostics {
    std::uint64_t accept_errors, resource_backoffs, configure_errors;
    std::uint64_t idle_evictions, header_timeouts, response_timeouts;
};
struct Status {
    std::string generation, backend;
    double sample_rate;
    std::uint64_t max_block, clock_epoch;
    std::size_t graph_count;
    std::optional<std::uint64_t> clock_anchor_frame;
    MuteState host_mute;
    HttpDiagnostics http;
};
struct SessionIdentity {
    std::string generation, id;
    std::optional<std::string> label;
    std::size_t schema_version;
};
struct Graph { std::string id; std::optional<std::string> label; };
struct Bus {
    std::string id, graph, port, direction;
    std::size_t channels;
};
struct Module { std::string id; bool panic_supported; };
struct Queue {
    std::string id, graph, input, kind, source;
    std::size_t capacity;
    bool midi, parameter, midi_writable, cancel_supported;
    std::vector<unsigned> native_indices;
};
struct ParameterChoice {
    std::int32_t value;
    std::string key;

    bool operator==(const ParameterChoice&) const = default;
};
struct Scalar {
    std::string input, key;
    std::optional<std::string> label, unit;
    double minimum, maximum, default_value, requested;
    std::optional<double> applied;
    bool writable;
    std::vector<ParameterChoice> choices{};
};
template<class T>
struct Page {
    std::string generation;
    std::size_t offset, total;
    std::vector<T> items;
    std::optional<std::size_t> next_offset;
};
struct ParameterPage : Page<Scalar> {
    std::uint64_t applied_sequence;
    std::optional<std::uint64_t> applied_frame_end;
};
struct EmergencyState {
    std::string generation;
    std::uint64_t request_id, completed_id, batches, discarded_events;
    bool pending;
};

// POSIX discovery lists metadata only; bearer credentials remain private.
struct LocalInstance {
    std::string instance;
    std::uint64_t pid;
    unsigned port;
};
std::vector<LocalInstance> discover();

namespace detail { struct Connection; struct StreamState; }

class CommandStream {
public:
    ~CommandStream();
    CommandStream(CommandStream&&) noexcept;
    CommandStream& operator=(CommandStream&&) = delete;
    CommandStream(const CommandStream&) = delete;
    CommandStream& operator=(const CommandStream&) = delete;

    std::uint64_t stream_id() const;
    bool pending() const;
    bool faulted() const;
    Receipt submit(const Command&);
    Receipt retry();
    void close();
    void abandon() noexcept;

private:
    friend class Client;
    CommandStream(std::shared_ptr<const detail::Connection>, std::uint64_t);
    detail::StreamState& state() const;
    Receipt send(bool retry);
    std::unique_ptr<detail::StreamState> state_;
};

class Client {
public:
    // Explicit port/token; pins generation at negotiation, never reconnects
    // to a new generation automatically. The token is not exposed by the API.
    Client(unsigned port, std::string token,
           std::chrono::milliseconds timeout = std::chrono::seconds(3));
    static Client connect_local(std::optional<unsigned> port = std::nullopt,
                                std::optional<std::string> instance = std::nullopt,
                                std::chrono::milliseconds timeout = std::chrono::seconds(3));
    Client(const Client&) noexcept = default;
    Client& operator=(const Client&) noexcept = default;

    const Capabilities& capabilities() const noexcept;
    Schedule arrival() const noexcept;
    Schedule at_frame(std::uint64_t frame) const noexcept;
    Status status() const;
    SessionIdentity session() const;
    Page<Graph> graphs(std::size_t offset = 0, std::size_t limit = 16) const;
    Page<Bus> buses(std::size_t offset = 0, std::size_t limit = 16) const;
    Page<Queue> queues(std::size_t offset = 0, std::size_t limit = 16) const;
    Page<Module> modules(const std::string& graph, std::size_t offset = 0,
                         std::size_t limit = 16) const;
    ParameterPage parameters(const std::string& graph, std::size_t offset = 0,
                             std::size_t limit = 16) const;
    EmergencyState panic_state(const std::string& graph, const std::string& module) const;
    EmergencyState cancel_state(const std::string& queue) const;
    CommandStream open_stream() const;
    void shutdown() const;

private:
    std::shared_ptr<const detail::Connection> connection_;
};

} // namespace grafite::client
