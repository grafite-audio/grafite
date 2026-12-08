# Extension and orchestration architecture

Decision review: 2026-12-08. Direction agreed with the maintainer;
detailed interfaces below are design constraints and staged proposals,
not implemented APIs or a frozen ABI. Review baseline: 135cb56
(5.10.6e1). This document complements ARCHITECTURE.md section 6.28
and supersedes earlier suggestions requiring one dual-mode synth.

## 1. Two independent application models

A standalone application links grafite::core and owns its processing
domain, lifecycle and I/O. It need not use the daemon, protocol, client
SDK or plugin loader. It may communicate with other systems by its own
means, but it does not automatically join a shared GRAFITE domain.

An orchestrated application delegates DSP to grafited. It owns
application logic, UI, project editing and graph definitions; the daemon
owns compiled graphs, devices, clocks, scheduling, event ingress and
resource arbitration. Audio edges inside the same domain stay inside
the host; no audio IPC or extra FIFO is required for synchronous routing.
Client disconnection is not inherently a request to stop the daemon.

Neither application must implement the other model. Shared recipes
and UI code are optional reuse, not a requirement. Keep grafite_synth
as the standalone reference and develop separate orchestrated examples.
An in-process trusted DSP plugin is a module provider, not a client.
External-process DSP bridges remain optional future work.

Central execution gives a global scheduling/routing view but also
shares CPU, memory and fault fate. It is not intrinsically faster than
every distributed implementation. Measure block deadlines and latency;
do not claim fault isolation or hard real-time guarantees from the
architecture alone.

## 2. Dependency boundaries

Proposed installable targets (names provisional except existing core):

| Target | Responsibility | Dependencies |
| --- | --- | --- |
| grafite::core | Portable nodes, graphs, runtime, events, sessions | No mandatory transport, loader or application |
| grafite::client | Typed control SDK | Protocol/transport; no mandatory DSP core |
| grafite::plugin_sdk | C ABI declarations and optional C++ authoring helpers | ABI headers; C++ helpers may use core headers privately |
| grafite::plugin_host | Discovery, native loading, adaptation and lifetime | Core and platform loader; optional |
| grafited | Central hosting and orchestration | Core, backend, service, optional plugin host |

Standalone applications may opt into plugin_host. Native backends
remain optional components. Keep the current portable header-only
core unless measurements or distribution requirements justify a
compiled component. No global mutable registry; each host owns its
catalog. No dependency from core to an SDK, daemon or application.
The shared in-tree service support is implementation code, not yet
a stable public client SDK. Keep one repository while contracts evolve.

## 3. Client SDK and wire contract

The current authenticated loopback HTTP v1 service supports discovery
and scalar/MIDI commands for a fixed loaded session; sessionctl.py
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
Keep credentials out of sessions. Evaluate private token files and
rotation; never auto-load binaries from a remotely supplied path.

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
RuntimeHost has fixed domain membership and one-shot driver lifecycle.

## 4. Typed composition and provider registration

Existing Node, ProcessContext, CompositeNode::GraphFactory and
PolyphonicVoiceNode::VoiceFactory already supply the execution
abstractions. The latter two accept C++ callbacks; they are not yet
declaratively constructible. Reuse them rather than creating a second
voice allocator, compiler or execution engine.

Keep scalar ModuleConfig for ordinary constructor options. Introduce
explicit typed hierarchical graph/voice template definitions only
where necessary, with symbolic boundary and parameter mappings,
versioned identity and deterministic resolution. Avoid a universal
untyped JSON object as the internal configuration API. Validate
recursion/cycles, depth and expansion budgets (voice count plus
reserve times child resources, buffers, events, CPU). Factories must
have consistent configured port schemas and create fresh independent
instances; no captured reference to a temporary registry. Voice
children must meet the existing real-time reset capability contract.
Composite and polyphonic definitions are portable across standalone
and daemon hosts; instrument-specific recipes remain application data.

ModuleRegistry currently stores typed constructor options and factories;
ModuleContracts stores symbolic port names/version separately. Introduce
a coordinated provider registration operation or catalog facade with
atomic validation/commit of factory, descriptor, contract and provider
lifetime. Preserve the existing low-level C++ registration use cases.
Do not make every Node dynamically loaded, or merge classes merely
to reduce their count. Built-ins and source-linked contrib providers
use the coordinated session::ModuleCatalog path (E2a). A provider
batch pairs each descriptor, factory and versioned contract, owns its
factory closures by value, and validates default instances before
publication. Provider IDs own qualified module keys (provider.id plus
a dot and suffix); provider revision is independent of contract
version. Duplicate providers and types are rejected. Candidate state
is copied and swapped only after every registration validates. This
setup-side operation is not concurrent and invalidates borrowed catalog
references on success; register providers before creating builders.
Configured instances still undergo full contract resolution.
Source-linked provider code remains resident; factories must own their
dependencies and nodes must not borrow temporary registration state.
There is no dynamic-library lifetime guarantee yet: the future plugin
host must pin code for factories and all created/retired instances,
including those that outlive the catalog. No unload or replacement.

Explicit event capabilities are needed: a queue without exposed scalar
parameters is not necessarily a MIDI receiver. Define event kinds,
source ownership, supported initialization/reset/emergency behavior,
parameter publication, latency and optional in-place processing
capabilities. Do not infer generic Panic from reset or MIDI CC120.
A receiver that does not advertise an operation must reject it.
Physical and virtual event producers need explicit arbitration.

## 5. Native DSP plugins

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

## 6. Validation gates and development sequence

- 5.10.6e1: accepted on 2026-12-08 after the maintainer confirmed
  ALL CHECKS PASSED and all eight CI jobs passed (48081853294).
  Individual native-test transcript was not supplied.
- 5.10.6e2: coordinated module registration and typed composition,
  declarative voice templates, explicit event capabilities and generic
  control binding. Exercise nested graphs, independent voices/reserve,
  sample-accurate events, RT reset and failure isolation of candidates.
  No plugin ABI freeze, live replacement or synth-specific host factory.
  E2a coordinates provider registration; E2b implements typed hierarchy
  and voice templates; E2c generalizes event/control capabilities.
- 5.10.6e3: minimal reusable client SDK using existing fixed-session
  discovery/control; two independent clients control two connected
  graphs in a precomposed session. Verify actual signal transfer with
  deterministic offline/null tests; do not claim dynamic graph creation.
  Keep standalone synth independent.
- Subsequent extension milestone: plugin ABI design/prototype, optional
  loader, external contrib module built against installed SDK, loaded
  without rebuilding host; compare built-in and plugin numerical
  output, event offsets, allocations, teardown, bad metadata/ABI,
  duplicate registration and failed candidate rollback. Exercise at
  least Linux/macOS, document Windows work separately; establish
  benchmark baselines before ABI stabilization.
- Subsequent orchestration milestone: resource ownership, stopped
  graph transactions, client arbitration, then safe live handover
  and retirement. Test competing clients, stale revisions, disconnects,
  quotas, timeouts and event loss/ordering; no claim of uninterrupted
  stateful replacement until verified.
- Keep native I/O and multicore as explicit milestones; coordinate
  ordering with profiling and needs. Do not postpone serial reference,
  deterministic mixing, deadline instrumentation or independent-instance
  safety until after a plugin ABI is fixed.

These milestones may overlap after prerequisite contracts are validated.
No new DSP module, protocol feature, plugin binary contract or runtime
behavior is implemented by this design review.

## References considered

- CLAP: https://github.com/free-audio/clap (C ABI, lifecycle, events,
  optional host extensions and thread-pool contract).
- LV2: https://lv2plug.in/c/html/group__lv2core.html (instance/port
  lifecycle, real-time capability distinctions).
- JACK: https://jackaudio.org/api/ (distributed client callbacks,
  routing and transport; a complementary model, not the initial
  central DSP architecture for GRAFITE).

### E2b1 implementation boundary

Session-local composite templates are fixed typed GraphDefinition recipes,
not installed provider modules. The builder checks dependencies and an
expanded structural budget before construction (including unused templates),
then resolves in dependency order. Factories own recipe and registry
snapshots; a resolved session retains its augmented registry. Limits are
configurable, defaulting to 64 templates, 8 nested levels and 16384
expanded structural units (nodes, declared boundary channels/ports,
links and exposures). This is not a bound on arbitrary factory memory,
internal buffer bytes or CPU time. The daemon also checks declared
limits within templates. No voice-template or event-capability API yet.

### E2b2 implementation boundary

A typed optional PolyphonyDefinition on a session-local template selects
PolyphonicVoiceNode. The same dependency DAG supports nested ordinary
and polyphonic types, with expanded cost multiplied by physical slots.
GraphBuilder populates the predeclared typed voice boundaries directly;
no extra CompositeNode and no additional boundary copy per voice.
Public parameter IDs are generated from symbolic keys and translated to
child IDs by the existing voice bus mechanism. The candidate voice graph
is compiled and checked for RT reset before publication; actual pool
preparation revalidates every slot. The completion signal is the voice
author's semantic responsibility, not inferable from a zero audio sample.

### E2b closing review (2026-12-08)

The portable GraphBuilder remains the single topology adapter. Local
registries own immutable dependency snapshots, not active DSP state.
Ordinary templates, including unused ones, now undergo candidate
compilation with the session spec, like voice templates. Resolution can
therefore prepare temporary DSP nodes; this is a stopped/setup operation,
not an interactive or real-time inspection API. Repeated resolution and
registry snapshots can cost setup time; measure before introducing a
cache. Structural units include declared boundaries, links and expanded
physical voice slots, not internal provider allocations or worst-case DSP
cost. Parameter keys and contract versions remain author-maintained;
incompatible changes require a version bump. Direct-only target forwarding
intentionally refuses ambiguous exposures. No implicit general event
capability is inferred from composite port names or from RT reset.

The public polyphonic.session.json example and generic daemon HTTP test
exercise the same JSON loader, MIDI queue, parameter discovery, applied
state save and reload as the monophonic session. E2c must replace the
current parameter-versus-raw-MIDI queue heuristic with explicit capability
and binding contracts, not hard-code this example into grafited.

### E2c1 implementation boundary

Input capabilities are obtained from configured nodes and propagated
through the existing routing and composite boundaries, not inferred
from names or absence of parameter metadata. Node providers can opt in
to MIDI using event_input_capabilities; the default exposes only the
already-declared scalar parameter descriptors. Registry inspection
checks that the parameter flag matches those descriptors. The graph
boundary advertises MIDI only when every direct recipient advertises
it and at least one recipient exists. Scalar controls require explicit
public exposure. This supports mixed input protocols without changing
SPSC ownership or the general EventBuffer contract.

The daemon consumes resolved graph/input capabilities for queue adapter
construction and discovery. Unclassified queues have no HTTP producer.
No provider or session-format duplication; incompatible module semantics
still require a module contract version bump. E2c2 will use these
capabilities for source binding; E2c3 must independently declare
emergency and applied-state operations. Implementation awaiting
validation; no new native hardware or ABI claim.

### E2c2a startup ownership boundary

Native binding is daemon-local startup configuration, not portable session
structure. Each native source index and destination queue are unique in
the startup plan; MIDI-only ingress is required. Native and virtual
control may operate concurrently on different queues, with no change to
SPSC ownership or timing primitives. Sharing a single ingress will require
an explicitly bounded arbitration design (E2c2b); do not simply expose
the native adapter to the service owner. No dynamic binding or ABI change.

### E2c2b explicitly shared ingress

The optional daemon --merge-midi-source binding retains the serialized
service queue and adds one independent native queue per selected index.
MIDI capability, uniqueness, exclusivity conflicts and expanded capacity
are checked at setup. Primary service order precedes ascending native
index on equal frames. Portable session definitions and the wire MIDI
payload are unchanged; no implicit per-source note ownership or live
mutation. Clients discover merged ownership via /v1/queues.
