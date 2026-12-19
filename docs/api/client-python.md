# Python client API reference

Distribution: `grafite-client`; public imports from `grafite_client`.
Python 3.8+ standard library at runtime. See the
[client guide](../guides/client.md) for setup, examples and common
control semantics. The
[public exports](../../python/grafite_client/__init__.py),
[client implementation](../../python/grafite_client/client.py) and
[read DTO definitions](../../python/grafite_client/_reads.py) are the
authoritative source. The underscore-prefixed modules, wire codecs
and CLI internals are private. The API remains experimental.

## Connection and resource discovery

`Client(port, token, timeout=3.0)` negotiates against numeric IPv4
loopback. Port is int 1–65535, token is a 32–128 character URL-safe
string, timeout is a finite positive number in seconds. Use a
practical socket timeout (default 3 seconds). This is a per-request
deadline, not a multi-page or lifecycle deadline.

`Client.connect_local(port=None, instance=None, timeout=3.0)`
selects a unique POSIX automatic-discovery instance, then negotiates.
The optional instance is a 32-digit lowercase hexadecimal string.
`discover()` returns a tuple of frozen LocalInstance dataclasses
(instance: str, pid: int, port: int); never contains a bearer.
Manual credentials do not require POSIX discovery. Read the
[trust and discovery rules](../guides/client.md#4-connect-and-discover-resources).

| Client property or method | Result |
| --- | --- |
| generation | str, pinned runtime identity |
| clock_epoch | int, pinned epoch |
| capabilities | Capabilities, immutable negotiation observation |
| arrival() | Schedule |
| at_frame(frame) | Schedule; frame is uint64-range int |
| status() | Status |
| session() | SessionIdentity |
| graphs(limit=16) | iterator of Page[Graph] |
| buses(limit=16) | iterator of Page[Bus] |
| queues(limit=16) | iterator of Page[Queue] |
| modules(graph, limit=16) | iterator of Page[Module] |
| parameters(graph, limit=16) | iterator of ParameterPage |
| panic_state(graph, module) | EmergencyState |
| cancel_state(queue) | EmergencyState |
| open_stream() | CommandStream |
| shutdown() | None on stopping acceptance |

The list methods start at offset zero, follow next_offset and validate
enumeration progress/total. They are lazy; network and page errors may
occur during iteration, not when the iterator is created.
To fetch fresh state, call the method again. Do not treat different
pages as one atomic applied snapshot. graph, module and queue are str
symbolic identifiers. No implicit stream registration on reads.

## Data types

The read DTOs are frozen dataclasses. All integer fields are int;
wire uint64s are checked and decoded exactly. Optional fields use
None; list-shaped fields become tuples. Values are observations, not
live mutable DSP objects.

| DTO | Public fields (types) |
| --- | --- |
| Capabilities | generation (str); clock_epoch, lead_frames, horizon_frames, max_block, active_streams, retained_outcomes, max_key_bytes, idle_timeout_ns, max_body_bytes, max_response_body_bytes, default_page_size, max_page_size, metadata_bytes (int); sample_rate (float); clock_anchor_frame (optional int); command_types, scheduling (tuple of str); state_polling, sequenced_retry, graceful_shutdown (bool) |
| Status | generation, backend (str); sample_rate (float); max_block, clock_epoch, graph_count (int); clock_anchor_frame (optional int); host_mute (MuteState); http (HttpDiagnostics) |
| MuteState | request_id, completed_id (int); requested_muted, completed_muted, pending (bool) |
| HttpDiagnostics | accept_errors, resource_backoffs, configure_errors, idle_evictions, header_timeouts, response_timeouts (int) |
| SessionIdentity | generation, id (str); label (optional str); schema_version (int) |
| Graph | id (str); label (optional str) |
| Bus | id, graph, port, direction (str); channels (int) |
| Module | id (str); panic_supported (bool) |
| Queue | id, graph, input, kind, source (str); capacity (int); midi, parameter, midi_writable, cancel_supported (bool); native_indices (tuple of int) |
| Scalar | input, key (str); label, unit (optional str); minimum, maximum, default_value, requested (float); applied (optional float); writable (bool); choices (tuple of ParameterChoice, empty for continuous) |
| ParameterChoice | value (int); key (str) |
| Page[T] | generation (str); offset, total (int); items (tuple of T); next_offset (optional int) |
| ParameterPage | Page[Scalar] fields; applied_sequence (int); applied_frame_end (optional int) |
| EmergencyState | generation (str); request_id, completed_id, batches, discarded_events (int); pending (bool) |

Bus direction is input/output. Queue kind is raw_midi, parameter, mixed
or unclassified; source is service, none, native_midi or merged.
native_indices are ephemeral. Omitted metadata is None, distinct from
empty str. default_value maps wire default; status represents a running
session and does not expose redundant wire mode/running constants.
Capabilities contains typed negotiated values instead of redundant
fixed protocol version fields.

These DTOs replace the earlier development dictionary API.
Do not index DTOs as dictionaries; use attributes. The CLI has its
own presentation codec preserving wire-shaped JSON for shell users.

## Commands and outcomes

Command objects are frozen dataclasses with the following constructors:

| Constructor | Arguments |
| --- | --- |
| Schedule(clock_epoch, frame=None) | int uint64; optional int absolute frame |
| Parameter(graph, input, key, value, schedule) | str keys, finite float or int, Schedule |
| Midi(queue, bytes, schedule) | str, tuple of 1–3 int bytes (0–255), Schedule |
| Mute(muted) | bool |
| Panic(graph, module) | str, str |
| Cancel(queue) | str |

Use a complete short MIDI message, not SysEx or running status.
Dataclasses do not perform all input checking at construction time;
submission validates/encodes the request before network I/O. Use a
tuple for Midi bytes; the SDK retains immutable encoded bytes once
a submission begins. The server validates domain and scheduling.
For usual scheduling use client.arrival() or client.at_frame(frame).

A returned Receipt is frozen, with generation (str), stream_id and
sequence (int), replayed (bool) and outcome (one of the following):

| Outcome | Fields |
| --- | --- |
| Queued | clock_epoch, scheduled_frame, adjustment_frames (int) |
| Operation | request_id (int) |
| Rejected | error (str) |
| Indeterminate | error (str; admission_indeterminate) |

Check isinstance(receipt.outcome, Queued), Operation, Rejected or
Indeterminate. A normal method return does not imply successful
admission or execution. In particular, domain rejection consumes
the sequence and does not raise RemoteError.

## CommandStream

Create only through Client.open_stream(); do not construct or clone
a stream using an existing ID. copy.copy/deepcopy are rejected.
Do not share an SDK object or stream concurrently between callers.
There is no implicit network cleanup on destruction.

| Property or method | Result | Behavior |
| --- | --- | --- |
| stream_id | int | Server-issued identity |
| pending | bool | Retained exact request |
| faulted | bool | New commands/retries disallowed |
| submit(command) | Receipt | Validate and submit next sequence |
| retry() | Receipt | Exact retry, explicit and same stream |
| close() | None | Release ledger state; refuses unresolved pending |
| abandon() | None | Local discard only |

An indeterminate receipt clears pending but faults the stream.
An outer error on retry faults it with pending retained. Repeating
close after a failed network close is a no-op locally. See the
[shared retry policy](../guides/client.md#retry-and-uncertainty).
A context manager or auto-close-on-finalization is not part of this API.

## Exceptions and diagnostics

| Exception | Meaning |
| --- | --- |
| ValueError / TypeError | Invalid local arguments or command type |
| ClientError | Stream lifecycle misuse |
| TransportError | Transport or incomplete response |
| ProtocolError | Unsupported contract, invalid HTTP/JSON or response fields |
| RemoteError | Explicit outer HTTP error; status (int), code (str) |
| UncertainSubmission | submit/retry could not obtain a trustworthy receipt |

The last four derive from ClientError, itself a RuntimeError.
Discovery can also raise RuntimeError or OSError for failed selection,
unsafe records and local filesystem errors; it does not normalize all
filesystem failures to ClientError. Catch these at the connection
boundary as appropriate. Python built-in errors (including numeric
overflow for extreme invalid arguments) are not all normalized.

Handle specific exceptions before a broad RuntimeError. A RemoteError
is not a domain rejection; during submission inspect stream.pending
and stream.faulted. Never log credentials, and do not automatically
repeat uncertain lifecycle calls. For polling, set a finite overall
deadline in addition to the SDK's per-request timeout. No async or
real-time safety guarantee.

See [Python SDK tests](../../tests/client/test_python_client.py) and
[real-daemon integration](../../tests/client/python_client_daemon.py)
for executable regression examples.
