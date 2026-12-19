# C++ client API reference

Public header: `<grafite/client/client.hpp>`. Namespace:
`grafite::client`. Link target: `grafite::client` (C++20 static archive).
See the [client guide](../guides/client.md) for setup, complete examples,
retry handling and common semantics. The
[public header](../../include/grafite/client/client.hpp) is authoritative
for exact declarations. API/ABI remain experimental.

## Connection and resource discovery

`Client(unsigned port, std::string token, std::chrono::milliseconds timeout = std::chrono::seconds(3))`
negotiates against numeric IPv4 loopback. Port 1–65535; token 32–128
URL-safe characters; timeout positive and at most 24 hours. The deadline
is per request, not the lifetime of the client or a multi-page traversal.

`Client::connect_local(std::optional<unsigned> port = std::nullopt, std::optional<std::string> instance = std::nullopt, std::chrono::milliseconds timeout = std::chrono::seconds(3))`
selects a unique automatic-discovery instance and negotiates. The
instance selector is 32 lowercase hexadecimal digits. Either selector
may be omitted. `discover()` returns `std::vector<LocalInstance>`.
The public LocalInstance fields are instance (string), pid (uint64),
port (unsigned), without a token.

Client handles are copyable and share immutable connection state;
a stream keeps that state alive independently of the creating handle.
Capabilities is returned by const reference, valid while the underlying
connection is alive. Avoid retaining this reference across Client
destruction or reassignment; copy the DTO if needed. Other returned
descriptors own their data. No thread-safety or audio-callback guarantee.

| Client method (const) | Result | Purpose |
| --- | --- | --- |
| capabilities() noexcept | const Capabilities& | Pinned negotiation |
| arrival() noexcept | Schedule | Ordered arrival |
| at_frame(uint64_t frame) noexcept | Schedule | Strict absolute frame |
| status() | Status | Runtime, clock, mute and counters |
| session() | SessionIdentity | Session ID and schema |
| graphs(offset=0, limit=16) | `Page<Graph>` | Graphs |
| buses(offset=0, limit=16) | `Page<Bus>` | Audio buses |
| queues(offset=0, limit=16) | `Page<Queue>` | Event queues and ownership |
| modules(graph, offset=0, limit=16) | `Page<Module>` | Top-level modules |
| parameters(graph, offset=0, limit=16) | ParameterPage | Scalars and applied publication |
| panic_state(graph, module) | EmergencyState | Scoped module operation |
| cancel_state(queue) | EmergencyState | Scoped queue operation |
| open_stream() | CommandStream | Register a stream |
| shutdown() | void | Explicit stopping acceptance |

Graph/module/queue arguments are const std::string&; offsets and limits
are std::size_t. Follow the returned next_offset to enumerate; there is
no cross-page atomic snapshot. See the guide for bounds.

## Data types

Below, uint64 means std::uint64_t, size means std::size_t, string means
std::string. Optional fields use `std::optional<T>`; collections use
`std::vector<T>`. These are owning values, not mutable handles into DSP.

| DTO | Public fields (types) |
| --- | --- |
| Capabilities | generation (string); clock_epoch, lead_frames, horizon_frames, max_block, idle_timeout_ns (uint64); sample_rate (double); clock_anchor_frame (optional uint64); active_streams, retained_outcomes, max_key_bytes, max_body_bytes, max_response_body_bytes, default_page_size, max_page_size, metadata_bytes (size); command_types, scheduling (vector string); state_polling, sequenced_retry, graceful_shutdown (bool) |
| Status | generation, backend (string); sample_rate (double); max_block, clock_epoch (uint64); graph_count (size); clock_anchor_frame (optional uint64); host_mute (MuteState); http (HttpDiagnostics) |
| MuteState | request_id, completed_id (uint64); requested_muted, completed_muted, pending (bool) |
| HttpDiagnostics | accept_errors, resource_backoffs, configure_errors, idle_evictions, header_timeouts, response_timeouts (uint64) |
| SessionIdentity | generation, id (string); label (optional string); schema_version (size) |
| Graph | id (string); label (optional string) |
| Bus | id, graph, port, direction (string); channels (size) |
| Module | id (string); panic_supported (bool) |
| Queue | id, graph, input, kind, source (string); capacity (size); midi, parameter, midi_writable, cancel_supported (bool); native_indices (vector unsigned) |
| Scalar | input, key (string); label, unit (optional string); minimum, maximum, default_value, requested (double); applied (optional double); writable (bool); choices (vector of ParameterChoice, empty for continuous) |
| ParameterChoice | value (int32); key (string) |
| `Page<T>` | generation (string); offset, total (size); items (vector T); next_offset (optional size) |
| ParameterPage | `Page<Scalar>` base; applied_sequence (uint64); applied_frame_end (optional uint64) |
| EmergencyState | generation (string); request_id, completed_id, batches, discarded_events (uint64); pending (bool) |

Bus direction is input/output. Queue kind is raw_midi, parameter, mixed
or unclassified; source is service, none, native_midi or merged.
native_indices are ephemeral startup source indices. The optional
metadata fields replace the wire omission flags; default_value is the
wire default field. Status represents a running session and therefore
does not expose redundant wire running/mode constants. Capabilities
contains typed negotiated fields instead of redundant fixed protocol
version fields. See [protocol](../CONTROL_PROTOCOL.md) for their meaning.

## Command and receipt types

Construct command aggregates in the following declaration order.
Command is `std::variant<Parameter, Midi, Mute, Panic, Cancel>`.

| Command | Fields in declaration order |
| --- | --- |
| Schedule | clock_epoch (uint64), frame (optional uint64) |
| Parameter | graph, input, key (string), value (double), schedule (Schedule) |
| Midi | queue (string), bytes (vector uint8_t), schedule (Schedule) |
| Mute | muted (bool) |
| Panic | graph, module (string) |
| Cancel | queue (string) |

A Schedule with frame=nullopt requests ordered arrival. Values must be
finite; use valid symbolic keys and 1–3 MIDI bytes. Domain validation
is performed by the service; admission does not imply execution.

Receipt fields: generation (string), stream_id and sequence (uint64),
replayed (bool), outcome (Outcome). Outcome is
`std::variant<Queued, Operation, Rejected, Indeterminate>`.

| Outcome | Fields |
| --- | --- |
| Queued | clock_epoch, scheduled_frame, adjustment_frames (uint64) |
| Operation | request_id (uint64) |
| Rejected | error (string) |
| Indeterminate | error (string; admission_indeterminate) |

Use std::get_if or std::visit to inspect the outcome. Never assume
every normal return means accepted. All uint64 fields preserve full
precision. Queued and Operation mean admission only.

## CommandStream

Obtain the move-only handle from Client::open_stream(). Its move
constructor transfers ownership; copy construction/assignment and move
assignment are deleted. Do not use a moved-from stream except to destroy
or abandon it. There are no implicit network operations on destruction.

| Method | Result | Behavior |
| --- | --- | --- |
| stream_id() const | uint64 | Server-issued identity |
| pending() const | bool | Exact request retained |
| faulted() const | bool | New commands/retries disallowed |
| submit(const Command&) | Receipt | Validate/encode and submit next sequence |
| retry() | Receipt | Explicit exact retry of pending request |
| close() | void | Close stream, refuses unresolved pending |
| abandon() noexcept | void | Local-only discard |

An indeterminate receipt faults the stream but clears pending.
Faulted with pending retained means close is not allowed; abandon
if no recovery is possible. Repeating close after a failed network
close is a no-op locally. See the shared
[retry policy](../guides/client.md#retry-and-uncertainty).

## Exceptions

| Exception | Meaning |
| --- | --- |
| std::invalid_argument | Local endpoint, selector, key, page limit or payload validation error |
| ClientError | Client lifecycle misuse or discovery selection failure |
| TransportError | Socket, deadline, descriptor I/O or incomplete response failure |
| ProtocolError | Invalid response/descriptor or unsupported contract |
| RemoteError | Explicit outer HTTP error; status() returns unsigned, code() returns const std::string& |
| UncertainSubmission | During submit/retry, transport/protocol failure leaves exact pending bytes |

The last four derive from ClientError, which derives from
std::runtime_error. Catch specialized exceptions before the base.
RemoteError is not a domain Rejected receipt. Ordinary allocation
or other standard-library exceptions are not a transaction guarantee.
Use a bounded application deadline for multiple requests/polls.
No automatic retry, reconnect or graph/notes cleanup is performed.

See [integration tests](../../tests/client/cpp_client.cpp) for exercised
commands and [external CMake consumer](../../tests/package/client_consumer/CMakeLists.txt)
for independent linking. These are test programs rather than public API.
