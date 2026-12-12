# ADR 0006 — Extension and control boundaries

Status: accepted architectural direction (2026-12-08), detailed SDK,
ABI and dynamic orchestration remain proposals, not implemented contracts.

Context: independently developed applications, client SDKs and module
providers require stable dependency boundaries without freezing immature
interfaces. Decision: separate transport-independent control semantics,
typed provider registration, a future optional native ABI and explicit
resource transactions. No mandatory transport/loader in core.

Alternatives: export C++ STL/Node across binary boundary, require clients
to link DSP core, automatically load libraries from session paths, live
mutation on registration. Rejected for ABI portability, trust and lifetime.

## Planned installable target boundaries

Current and planned installable targets (client/plugin names provisional):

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
is a source-build application. Client/plugin target names remain
planning constraints, not available CMake exports. See the [packaging reference](../architecture/extensions.md).
The 2026-12-12 S5 decision retains the compiled setup-side codec after
paired build-cost measurements (STATUS); no stable C++ ABI is implied.
SessionBuilder remains header-only.

## Client and resource design constraints

The current standard-library sessionctl.py client
is a working example, not a reusable SDK. Its narrow empty-body
request grammar and fixed response limits are unsuitable for arbitrary
graph upload as-is. Extend the protocol deliberately with bounded
bodies, validation, structured errors, pagination and explicit
capability/version negotiation when required. Reuse an appropriate
HTTP implementation rather than expanding an ad-hoc parser indefinitely.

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
SDK first verifies two independent clients and actual signal transfer
in a precomposed connected session. Dynamic orchestration then adds
ownership, revision-checked stopped transactions, conflict handling and
bounded live handover/retirement with explicit generations and state
policy. No initial live unload or native fault isolation. See
[roadmap](../ROADMAP.md) for sequence and [extensions](../architecture/extensions.md)
for current implementation.

## Design references

- CLAP: https://github.com/free-audio/clap
- LV2: https://lv2plug.in/c/html/group__lv2core.html
- JACK: https://jackaudio.org/api/
