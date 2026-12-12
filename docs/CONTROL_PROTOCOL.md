# Local control protocol (development contract)

Semantic protocol **1.0**, HTTP adapter **v2**. These versions are
independent of GRAFITE software, session schema, module contracts and
runtime generation. E3d.2a implements admission only; resource discovery
and paginated state reads and complete OpenAPI follow in E3d.2b.
This is not a frozen public SDK or remote API.

## Transport and negotiation

Use numeric IPv4 loopback, the existing listener and bearer token.
All routes require authentication; Host/Origin checks and absolute
deadlines apply. See [services](architecture/services-and-applications.md).
One request per connection. JSON POST bodies are enabled on the exact
three mutation routes below. Content-Type application/json and a
canonical Content-Length are required for nonempty bodies.
GET /v2/capabilities returns protocol_version "1.0", http_api_version 2,
generation (32 lowercase hex digits), clock_epoch, lead_frames,
horizon_frames, sample_rate, max_block, clock_anchor_frame (nullable),
retry limits and max_body_bytes. The anchor is an observation, not an
execution or DAC position. Clients must verify the advertised version
and generation before mutation; unknown versions reject, no downgrade
or automatic replay. All POSTs require protocol_version and generation.
There is no v2 shutdown route.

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

All E3d.2a response objects have fixed fields and bounded strings;
resource lists are not yet exposed via v2. v1 remains available with its
original response shapes and empty-body mutations, without retry identity.
No third-party dependency is introduced.
