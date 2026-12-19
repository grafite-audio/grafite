# Local control protocol (development contract)

Semantic protocol **1.0**, HTTP adapter **v2**. These versions are
independent of GRAFITE software, session schema, module contracts and
runtime generation. Admission and generation-bound discovery/state reads
are implemented. See [OpenAPI 3.1.1](openapi/control-v2.json) for the HTTP
schema; this document specifies semantic guarantees. This is not a
frozen public SDK or remote API. For application development, use the
[client guide](guides/client.md), [C++ API reference](api/client-cpp.md)
or [Python API reference](api/client-python.md).

## Transport and negotiation

Use numeric IPv4 loopback, the existing listener and bearer token.
All routes require authentication; Host/Origin checks and absolute
deadlines apply. See [services](architecture/services-and-applications.md).
One request per connection. JSON POST bodies are enabled on the exact
four POST routes below. Content-Type application/json and a
canonical Content-Length are required for nonempty bodies.
GET /v2/capabilities returns protocol_version "1.0", http_api_version 2,
generation (32 lowercase hex digits), clock_epoch, lead_frames,
horizon_frames, sample_rate, max_block, clock_anchor_frame (nullable),
retry limits, max_body_bytes, max_response_body_bytes, default_page_size,
max_page_size, metadata_bytes, command_types, scheduling, state_polling,
sequenced_retry and graceful_shutdown. The anchor is an observation, not an
execution or DAC position. Clients must verify the advertised version
and generation before mutation; unknown versions reject, no downgrade
or automatic replay. All POSTs require protocol_version and generation.
POST /v2/shutdown is an explicit lifecycle operation outside the command
ledger. It requires the exact protocol_version and generation fields and
returns 202 {"stopping":true} on acceptance. The service drains prepared
responses, stops and saves if configured and healthy. Acceptance is not
proof of successful stop or save. Never replay shutdown automatically
across generations; a lost response leaves the outcome uncertain.

All 64-bit wire counters/IDs/frames are canonical unsigned decimal
JSON strings (0 or nonzero digit followed by digits, <= uint64 max).
Small bounded counts and byte values are JSON integers; parameter value
and sample_rate are finite JSON numbers. Strings are valid UTF-8;
resource keys follow the existing ASCII grammar. JSON parsing rejects
unknown/duplicate fields, trailing data, invalid Unicode and nonfinite
numbers. Syntax limits: document 8192 bytes, decoded string 128 bytes,
64 values (root included), depth 6 (root zero), number token 128 bytes.
Requests have exact fields; member order is irrelevant.

## Endpoints

| Method | Path | Fields in addition to protocol_version, generation |
| --- | --- | --- |
| GET | /v2/capabilities | no body |
| POST | /v2/streams/open | none |
| POST | /v2/streams/close | stream_id |
| POST | /v2/commands | stream_id, sequence, command |
| POST | /v2/shutdown | none (explicit lifecycle request) |

Open returns 200 with generation, stream_id, next_sequence "1".
Registration is not deduplicated; a lost response may leave an abandoned
stream which expires. Close returns 200 {"closed":true}; it only releases
ledger state, not runtime resources. No implicit stream registration.

Command object exact fields by type:

| type | Other fields |
| --- | --- |
| parameter | graph, input, key, value, schedule |
| midi | queue, bytes (array of 1–3 integer bytes), schedule |
| mute | muted (boolean) |
| panic | graph, module |
| cancel | queue |

Schedule exact fields clock_epoch (decimal string) and frame (decimal
string or null). Null is ordered arrival; explicit frame is strict.
See [ADR 0006](decisions/0006-extension-boundaries.md) for admission,
producer watermark, horizon and scheduling semantics.

## Outcomes and retry

A consumed sequence returns a receipt with generation, stream_id,
sequence, replayed (boolean), outcome. The latter is exactly one of:

| HTTP status | kind | Other fields |
| --- | --- | --- |
| 202 | queued | clock_epoch, scheduled_frame, adjustment_frames |
| 202 | operation | request_id |
| 200 | rejected | error (stable control error identifier) |
| 200 | indeterminate | error = admission_indeterminate |

A receipt is not a per-event processing acknowledgement. Domain
rejection consumes the sequence and is retained. An exact retry returns
the same outcome and status with replayed=true. Indeterminate faults the
stream for new commands. An outer error has only {"error":"identifier"}
and does not consume a new sequence: malformed_command/invalid_sequence
400, unsupported_protocol_version/stale_generation/sequence_gap/
sequence_conflict/outcome_expired 409, unknown_stream 404, stream_limit
429, stream_id_exhausted/stream_faulted 503. Transport errors may also
occur before admission. A missing response does not imply nonadmission.
Retain the exact typed request and retry on the same generation, stream
and sequence; never automatically replay after restart or on a new stream.

Examples (substitute advertised generation and stream ID):

```json
{"protocol_version":"1.0","generation":"0123456789abcdef0123456789abcdef","stream_id":"1","sequence":"1","command":{"type":"parameter","graph":"voice","input":"parameters","key":"master_gain","value":0.04,"schedule":{"clock_epoch":"1","frame":null}}}
```

## Discovery and state reads

Except capabilities, GET routes require generation=<advertised generation>
as a query field. No request body or percent encoding. Unknown, duplicate,
missing or malformed query fields reject with 400 invalid_query; stale
generation rejects with 409 stale_generation. Case-sensitive path keys
follow the symbolic grammar. No stream registration is needed for reads.

| GET path | Shape |
| --- | --- |
| /v2/status | generation, clock anchor, rate, block, graph count, host mute, running, mode, backend, HTTP counters |
| /v2/session | generation, identity, label, schema version |
| /v2/buses | paged logical input then output buses in declaration order; not native device channels |
| /v2/graphs | paged graphs in declaration order |
| /v2/graphs/{graph}/modules | paged modules in lexical key order |
| /v2/graphs/{graph}/parameters | paged scalar descriptors in input/key order |
| /v2/queues | paged queues in declaration order |
| /v2/graphs/{graph}/modules/{module}/panic | scoped emergency completion |
| /v2/queues/{queue}/cancel | scoped emergency completion |

Only list routes accept offset (default 0) and limit (default 16, 1–64),
canonical nonnegative decimal query integers. Offset greater than total
returns 400 invalid_offset; offset equal to total is an empty final page.
Each page contains generation, offset, total, items and next_offset
(integer or null). Continue with the returned offset, not offset+limit:
the response budget can shorten a page. Stable enumeration for one run;
there is no cursor state or frozen snapshot held by the service.

The JSON response budget is 61440 bytes (HTTP encoded limit 65536).
Descriptors are copied only for the requested window. Labels and units
longer than 1024 UTF-8 bytes are returned as null with label_omitted or
unit_omitted=true; no truncation or modification of stored metadata.
Empty strings are distinct from omitted metadata. Identifiers remain
complete. An omitted unit must not be interpreted as dimensionless.
Escaped items have an independent 16384-byte bound; serialization
checks the byte budget before appending, reserves page closure and
returns 500 response_too_large if even one item cannot fit or cannot
be represented. Numeric fields must be finite.

Parameter descriptors optionally include choices: an array of 2..32
objects with exactly value (signed 32-bit JSON integer) and key
(symbolic ASCII key, at most 64 bytes). Values are strictly ascending;
keys are unique. Minimum and maximum equal the extreme choices;
default, requested and any nonnull applied value are members. Absence
of choices denotes the legacy continuous interval. Choice metadata is
never truncated or omitted to fit a page. This is additive discovery
on protocol 1.0/v2; existing parameter commands retain their numeric
value and existing parameter_out_of_range rejection for nonmembers.
Older clients that ignore the optional metadata still receive server
validation but cannot infer allowed choices from bounds. No event,
session or preset format change; existing clients should be rebuilt
against the experimental C++ SDK if consuming its changed DTO layout.

Parameter pages include applied_sequence and applied_frame_end
(decimal strings, frame nullable). One publication per page; sequence
zero means no applied publication and applied values are null.
Requested values are control-side state, not part of the publication.
Different pages may refer to different publications. Do not infer
per-command execution from snapshot equality or elapsed frame count.
Mute completion is observed via status; scoped panic/cancel completion
includes request_id, completed_id, pending, batches, discarded_events.
Operation IDs are per resource; mute supersession and emergency prefix
coalescing retain their existing semantics. Unknown resources return
404; unsupported emergency state returns 409 emergency_unsupported.

The generic daemon's development-only v1 adapter was retired in E3d.3;
its routes return 404 unknown_endpoint when authenticated. Recognized
v2 routes with a wrong GET/POST method return 405 method_not_allowed
(subject to transport framing checks). The standalone synth retains its
separate v1 API. No third-party dependency is introduced.
The OpenAPI JSON is checked against real v2 responses using a deliberately
limited standard-library schema checker; it is not a general OpenAPI
validator. JSON Schema maxLength counts characters; the checker also
enforces the GRAFITE UTF-8 byte budget and exact uint64 upper bound.
Byte limits, query grammar, ordering and
retry/RT semantics additionally require behavioral tests.
