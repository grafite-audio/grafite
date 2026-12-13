# ADR 0006 — Extension and control boundaries

Status: accepted architectural direction (2026-12-08), with the local
control protocol, independent SDKs and precomposed-session demonstration
implemented in E3. Public SDKs are experimental; native plugin ABI
and dynamic orchestration remain proposals.

Context: independently developed applications, client SDKs and module
providers require stable dependency boundaries without freezing immature
interfaces. Decision: separate transport-independent control semantics,
typed provider registration, a future optional native ABI and explicit
resource transactions. No mandatory transport/loader in core.

Alternatives: export C++ STL/Node across binary boundary, require clients
to link DSP core, automatically load libraries from session paths, live
mutation on registration. Rejected for ABI portability, trust and lifetime.

## Planned installable target boundaries

Current and planned component boundaries (plugin target names provisional;
grafited remains a source-build application):

| Target | Responsibility | Dependencies |
| --- | --- | --- |
| grafite::core | Portable nodes, graphs, runtime, events, typed session definitions | No mandatory transport, loader or application |
| grafite::session | Compiled setup-side JSON codecs and migration | Core; no transport, backend or application |
| grafite::client | Typed control SDK | Protocol/transport; no mandatory DSP core |
| grafite::plugin_sdk | C ABI declarations and optional C++ authoring helpers | ABI headers; C++ helpers may use core headers privately |
| grafite::plugin_host | Discovery, native loading, adaptation and lifetime | Core and platform loader; optional |
| grafited | Central hosting and orchestration | Core, session, backend, service, optional plugin host |

Standalone applications may opt into plugin_host. Native backends
remain optional components. Keep the current portable header-only
core unless measurements or distribution requirements justify a
compiled component. No global mutable registry; each host owns its
catalog. No dependency from core to an SDK, daemon or application.
The shared in-tree service support is implementation code, not yet
a stable public client SDK. Keep one repository while contracts evolve.

The package installs grafite::core and grafite::session; grafited
is a source-build application. E3e.2 exports the optional static
grafite::client target on POSIX. E3e.3 adds a client-only configuration,
independent Python distribution and external consumer tests; plugin
targets remain planning constraints. See the [packaging reference](../architecture/extensions.md).
The 2026-12-12 S5 decision retains the compiled setup-side codec after
paired build-cost measurements (STATUS); no stable C++ ABI is implied.
SessionBuilder remains header-only.

## Client and resource design constraints

The standard-library sessionctl.py launcher now delegates generic
control operations to the independent Python SDK. The narrow local protocol
is not intended for arbitrary graph upload. Extend the protocol deliberately with bounded
bodies, validation, structured errors, pagination and explicit
capability/version negotiation when required. Retain the deliberately narrow native HTTP implementation as decided
below; revisit if scope or evidence justifies an external library.

Define one language-neutral control contract, with C++ and Python
wrappers developed incrementally against it; JavaScript/TypeScript
only when justified. Transport is replaceable; HTTP remains the
initial control-plane transport. No mandatory dependency on DSP
headers for clients, no audio buffers or arbitrary executable code
over the control protocol, no network/JSON/file I/O in processing.
Do not add an abstraction for each hypothetical transport upfront.

Start with connect/authenticate, discover session/graphs/modules,
read descriptors and requested targets, queue timed parameter/MIDI
commands, handle errors and disconnects. Expose a queued acknowledgement
separately from applied target or transaction completion. Scheduling
uses the DSP timeline, explicit lead and clock generation; it is not
DAC presentation time. Handle timeouts without blind retries of
non-idempotent MIDI/events; use command identity/deduplication where
retry semantics are required. State publication is bounded, versioned
and fanned out from a control-side consumer, not direct live reads.
Keep credentials out of sessions. The agreed direction is automatic
local protected runtime discovery with explicit environment override;
never auto-load binaries from remotely supplied paths.

For multi-client orchestration distinguish persistent symbolic keys
from generation-scoped live resource handles. Define ownership,
explicit sharing, permissions (including admin operations), conflict
policy, stale-handle rejection, quotas and disconnect behavior before
dynamic creation. Current single bearer token does not provide
per-client isolation. Clients submit through a serialized control
owner; they must never become concurrent producers of an existing
SPSC queue. Separate client lifecycle from graph lifecycle; choose
explicit persistent resources and opt-in ephemeral leases rather than
assuming every disconnect deletes a graph.

Graph creation, cross-graph routing, removal and session replacement
are transactions over a complete candidate plan. First support
stopped commits, with expected revision, validation and rollback;
no partially active plan. A future live commit needs prepared
resources, bounded block-boundary handover, event-generation policy,
state preservation/reset policy, delayed reclamation off audio
thread, and transition/latency tests. Do not equate adding a plugin
to the catalog with inserting a node into a running graph. Existing
RuntimeHost has fixed domain membership and a one-shot driver session.

## E3 control design (accepted direction)

The 2026-12-12 E3a inventory found that the generic daemon's
session_service.cpp combines routing, validation, operation semantics
and JSON. Extract a server-side control service with typed inputs,
descriptors and results before introducing new wire behavior. During
E3b–E3d.2 the v1 adapter mapped existing operations and error identifiers
without changing their observable behavior; E3d.3 retires it. Keep the existing standalone handler and
transport working; no new public protocol library is required for
the extraction. Direct domain tests supplement existing HTTP tests.

### Identity and compatibility

Distinguish semantic protocol major/minor, HTTP adapter version,
implementation version, session schema, module/voice contracts and
future plugin ABI. Negotiate a mutually supported semantic version
and explicit capabilities; unsupported major, missing required
capability or unavailable operation must reject before mutation.
Minor extensions must preserve existing meanings and required fields.
During the transition preserve v1 as a regression reference; use a new
adapter version for incompatible wire changes. Decision (2026-12-13):
retire the generic development-only v1 adapter before E3e, retaining
HTTP v2 / protocol 1.0 and the separate standalone synth API.

Persistent resource addresses remain symbolic and case-sensitive:
graph, graph/module, graph/input/parameter key, or queue ID.
Runtime references add resource kind and an opaque run generation
generated at every daemon launch, including manual-token mode.
Do not use PID, token, port or session name as generation.
A fixed prepared topology needs only one generation initially.
Clock epoch is logically distinct even if tied to the one-shot run;
stale generation or epoch rejects before admission. Revisions identify
configuration changes, not command counters or snapshot sequences.
Do not invent optimistic concurrency for immutable topology; reserve
expected revision for future structural transactions. Choose a lossless
wire representation of 64-bit frames and counters (canonical decimal
strings in the new JSON adapter are the preferred candidate).

### Admission, timing and completion

A receipt proves admission, not execution. Requested scalar target is
the last accepted request on the control owner; scheduled frame is
the actual frame assigned to an admitted timed event. Queued events
can later be cancelled, dropped, late-clamped or lost on shutdown.
Applied means receiver execution only when directly evidenced.
Effective values are receiver-specific and may lag through smoothing.
Committed is reserved for validated structural/configuration
transactions, not HTTP acceptance or persistence on shutdown.
Keep existing mute supersession and emergency coalescing semantics;
their request/completion IDs are distinct from transport command IDs.
Do not infer per-event execution from elapsed frames or equality
of requested and applied snapshots. General per-event execution
acknowledgements are deferred unless a bounded evidence mechanism
is justified; the SDK must expose this limitation explicitly.

Offer arrival scheduling with disclosed lead and actual accepted frame,
and strict absolute-frame scheduling in the current clock epoch.
Preserve ordered arrival correction. The
absolute-frame path must reject stale clock, out-of-range horizon and
regressive queue order rather than silently reorder. Define late
admission and late delivery separately; a valid enqueue can still be
late at consumption. Select and test a bounded horizon before exposing
the API. A future event advances the producer watermark and can block
earlier events on the same queue, including other clients. Do not
introduce implicit sorting or a new producer per client.

### Bounded retries

Use server-issued monotonic command stream IDs scoped to the run
generation. A stream is not authentication or an ownership lease.
One outstanding mutation per stream initially; independent streams
interleave on the serialized control owner. Explicit registration,
never implicit reopen; close or expire without graph/queue effects.
IDs start at one and exhaust rather than wrap; no tombstone map.

E3c.2 implements fixed bounds: 32 active streams, 64 retained outcomes
per stream, 128 bytes per symbolic key, 120 seconds monotonic idle
expiry, lazy reclamation on ledger calls. These are initial policy
limits, not DSP limits. Exact canonical typed comparison uses bounded
keys, normalized finite numeric zero and only active MIDI bytes, not
a hash or raw JSON. Malformed commands (invalid key grammar, nonfinite
value or impossible MIDI size) do not consume a sequence. Generation
and stream errors, zero/gap/conflict/expired sequence likewise do not.
A well-formed next sequence reserves a preallocated ring slot and
advances the watermark before domain admission. Domain rejections
consume the sequence; exact retained retries return the stored result
without a new submission, even if a later retry could succeed. A
consumed sequence outside retention returns outcome_expired, never
reexecutes. Only new admitted-to-domain attempts and exact replays
refresh existing stream activity. Unknown/expired streams reject;
no implicit creation or reuse. Unexpected callback exceptions retain
admission_indeterminate and fault the stream for further new commands;
retained results remain readable through identical retries. No
fallible allocation or serialization between side effect and recording.

Retry only the same generation, stream, sequence and canonical command.
A new stream after timeout cannot recover an uncertain old outcome.
Restart invalidates all receipts; no persistent exactly-once or
execution guarantee. Never automatically replay MIDI on reconnect.
The new wire adapter must use sequenced admission, not the internal
unsequenced primitive. The retired generic v1 no longer bypasses the
ledger; shutdown is an explicit generation-bound lifecycle request,
not a DSP command. Registration
itself is not retry-deduplicated and an abandoned stream can expire.
Wire negotiation and registration/close response syntax are specified
in [CONTROL_PROTOCOL](../CONTROL_PROTOCOL.md).

### Transport and SDK

LocalHttp accepts one GET/POST per connection, 8 KiB header and
8 KiB opt-in JSON body, 512-byte target, eight peers, 250 ms absolute
request deadline and one-second response deadline. Its 64 KiB encoded
response cap is checked before concatenation. v2 reads use bounded
serialization and generation-bound stable enumeration (60 KiB JSON,
up to 64 items). Each snapshot page must identify its
publication sequence; separate requests are not globally atomic.
Preserve numeric loopback binding, exact Host/Origin checks and bearer
authentication. Do not allow arbitrary proxy, redirect or remote URL
handling to leak local credentials. No permissive CORS or public API.

Decision (maintainer, 2026-12-12): retain the internal LocalHttp
transport for this deliberately narrow loopback-only protocol. Avoid
mandatory third-party dependencies unless a substantial demonstrable
correctness, security, performance, portability or sustainability
benefit justifies them. Isolate optional dependencies behind private
implementation boundaries. The [transport experiments](../../develop/experiments/transport/README.md)
are historical evidence, not required gates; no Boost, MHD, cpp-httplib
or libcurl dependency is selected. Revisit only if testing or scope
shows a concrete need. No remote/public HTTP claim.

Support one HTTP/1.1 request per connection, GET/POST, explicit JSON
POST body opt-in on exact routes, 8 KiB header and 8 KiB body limits,
strict decimal Content-Length, no transfer or content encoding,
Expect, Upgrade, keepalive, pipelining, percent decoding or duplicate
headers. Validate Host, Origin and authentication before receiving the
remaining body. One absolute 250 ms request deadline covers both
header and body; response deadline remains 1 s. Reject excess bytes
already received; close the connection after one response and never
dispatch a second message. Keep the existing single control owner,
connection budgets and standalone empty-body handler. Strict ASCII request
target/header subset; JSON UTF-8 validation belongs to the wire adapter.
Test malformed framing, exact limits, fragmented input, slow peers,
saturation and shutdown. The v2 adapter bounds JSON parsing and
resource serialization. No worker bridge or second listener planned.
Consider a dedicated fuzz harness before broader exposure.

Use a language-neutral semantic reference and an OpenAPI description
of the new HTTP adapter; derive conformance fixtures from those
contracts. JSON schemas and DTOs do not define DSP timing guarantees.
Use bounded polling initially, no mandatory SSE or WebSocket. A future
notification fan-out must occur off the DSP path with explicit loss,
backpressure and disconnection behavior.

The C++ client is an optional compiled target, static initially,
without public or private DSP/session dependency. Check source and
installed client-only builds, relocatable exports and transitive
transport dependencies without imposing them on core/session consumers.
Prefer a minimal bounded native-socket HTTP client for C++ (POSIX initially,
Winsock later); no mandatory libcurl. The Python SDK uses the standard
library initially; both clients
implement the same semantic contract, not C++ bindings. Close/disconnect
only releases client resources, never implicitly removes graphs,
cancels notes or shuts down the daemon. A two-process demonstration
must measure the effect of downstream control on actual routed samples,
not merely observe HTTP success or aggregate nonzero metering.

Design references (candidate evaluation, not dependencies):
- https://www.boost.org/libs/beast/
- https://www.gnu.org/software/libmicrohttpd/
- https://github.com/yhirose/cpp-httplib
- https://curl.se/libcurl/
- https://spec.openapis.org/

## Optional native plugins

Target a small versioned C binary boundary and optional C++ authoring
wrappers; do not export Node, ProcessContext, std::function, STL,
C++ exceptions or allocator ownership across a shared-library boundary.
A same-build C++ plugin may be useful for an experiment, but it is
not the public binary contract. An ABI is specific to OS, architecture,
calling convention and supported data representation; it does not
make one compiled binary portable across platforms.

Before freezing a custom ABI, compare a minimal adapter to CLAP and
LV2 with a native GRAFITE module. Both standards have established
host/plugin lifecycle contracts. GRAFITE may need its own narrow
provider ABI for structural graph composition and typed events,
but existing plugin formats should not be reimplemented unnecessarily.
Decide the boundary after an external-build prototype and benchmark;
compatibility adapters are distinct from the native provider contract.
CLAP and LV2 are design references, not dependencies or promised
compatibility.

Use fixed-width fields, explicit ABI version/struct sizes and feature
negotiation, opaque instance handles, documented calling convention
and symbol visibility. Separate provider identity/version, module
semantic contract version, ABI version, session schema and wire
protocol version. Multiple module types per provider are possible.
Manifest discovery should not execute native code; detect missing
providers and duplicate type IDs before commit. External module IDs
must be globally qualified; no automatic overriding of built-ins.
Plugin metadata is copied or lifetime-pinned; create/destroy and
allocation ownership stay on the same side of the ABI.

Specify create/configure/prepare/process/reset/destroy and optional
capabilities before exporting functions. Audio buffers and bounded
event views are borrowed for a block only; define sample format,
layout, strides, frame offsets, input/output alias rules, overflow
policy and lifetime. Convert representations using preallocated
adapters when needed, never assume a zero-copy path for every format.
No heap allocation/free, blocking locks, I/O, logging, dynamic
loading or exceptions in the real-time path. Host controls thread
scheduling; same instance is never processed concurrently, but
independent instances may run on different worker threads in future.
No reliance on a fixed OS audio-thread identity or global mutable DSP
state; explicit thread affinity/capabilities for exceptions. Avoid
plugin-owned pools competing with host scheduling by default.
Preparation and teardown occur only when safe; optional RT reset
is a stronger separate guarantee. A return-code failure can follow
a defined bounded silence/error policy; a native crash or infinite
loop is not safely recoverable in-process.

Initial loader is optional, local, explicit and for trusted native
code. Use approved search paths and manifests, never resolve arbitrary
library paths from session documents or client requests. Load at
startup first. Later permit control-side catalog additions while
audio runs only if preparation/registration cannot interfere with
active resources; no live graph mutation implied. Pin provider code
until all instances, callbacks, descriptors, factories, candidates
and retired plans are destroyed. First implementation may retain
loaded libraries for the entire host lifetime; no live unload or
hot replacement. Native in-process code is not sandboxed. A validation
probe can catch some errors but cannot certify safety. For untrusted
plugins consider out-of-process isolation as a separate architecture,
not an implicit guarantee of the loader.

## Consequences and validation

Source-linked ModuleCatalog is the current implementation, not a loader.
Prototype external trusted native provider and compare CLAP/LV2 before
freezing a narrow C ABI with optional C++ wrappers. Measure numerical,
event offsets, allocations, teardown, bad metadata/ABI, duplicate
registration and candidate rollback; test macOS/Linux, document Windows.
E3f verifies two independent clients and actual signal transfer
in a precomposed connected session; see the [example](../../examples/multi_client/README.md)
and acceptance record in STATUS. Future dynamic orchestration adds
ownership, revision-checked stopped transactions, conflict handling and
bounded live handover/retirement with explicit generations and state
policy. No initial live unload or native fault isolation. See
[roadmap](../ROADMAP.md) for sequence and [extensions](../architecture/extensions.md)
for current implementation.

## Design references

- CLAP: https://github.com/free-audio/clap
- LV2: https://lv2plug.in/c/html/group__lv2core.html
- JACK: https://jackaudio.org/api/
