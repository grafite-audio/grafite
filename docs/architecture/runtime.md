# Execution domains, runtime and lifecycle

[Architecture overview](../ARCHITECTURE.md) · [Development](../DEVELOPMENT.md) · [Roadmap](../ROADMAP.md)

This reference describes the current implementation and its contract. Validation
records and earlier contracts belong to [history](../history/2026-12-08-pre-consolidation/MANIFEST.md)
and [STATUS](../STATUS.md). Future work belongs to the roadmap.

## Domain ownership and timeline

ExecutionDomain owns a fixed set of CompiledGraphs; the primary graph
is inline and extra graphs are stored in a vector. IDs are strongly typed,
positive and assigned in registration order (primary = 1; zero invalid).
They are domain-local, build-scoped, not persistent application keys.
Qualified audio/event addresses include graph ID and directed local port
ID. Resolve once during setup; reject unknown IDs and ports. Primary
unqualified accessors remain compatible, and spec() reports the primary
graph's event capacity, not a global event limit. Member graphs must
share sample rate and maximum block size; per-graph event capacity may
differ. A single-graph constructor remains noexcept without a container
allocation for the primary graph.

The caller supplies N frames; all graphs see the same start F, execute
once per valid nonzero block, and the domain advances F by N once.
No domain thread is created. Zero and oversized requests do not modify
state. reset propagates to all graphs, resets position, and retains
buffer storage. External input clearing remains caller responsibility.
Cached views survive supported moves/reset, not active-owner movement.

## Audio routing and scheduling

DomainAudioConnection connects qualified output/input addresses.
Validation requires existing directed ports, distinct graphs and equal
channel counts; identical source/destination pairs are duplicates.
Fan-out and multiple distinct contributors to one input are permitted.
The structural validator does not itself validate global acyclicity.
compile_domain_execution_order uses Kahn's algorithm, minimum graph ID
as deterministic tie-breaker, and counts each distinct port edge.
Isolated graphs occur once; cycles reject. Order compilation alone
does not install a plan.

A connected constructor validates, compiles and prebinds source/destination
views; transferred graphs are destroyed if setup fails. The descriptor
span need not outlive setup. Steps store graph registration indices, not
movable graph addresses. Before each graph, copy the first contributor's
active prefix and accumulate subsequent contributors in Sample precision.
For instantaneous routes, sort by destination graph/port then source
graph/port at setup. This
gives deterministic summation order for fixed IDs regardless of route
descriptor permutation, not cross-platform bitwise equality. No extra
buffer or block delay, channel conversion, normalization, clipping or
per-route gain. Routed inputs are exclusive to the domain and reject
external writable lookup; callers must not use old pretransfer views.
External unrouted inputs remain explicit. No-connection path executes
registration order without installing a routing plan.

### Explicit delayed routes

DomainDelayedAudioConnection is a separate route kind between qualified
output/input ports, including ports of the same graph. The delay is a
fixed positive integer number of frames D, at least the prepared maximum
block size. Ports must exist, have matching nonzero channel counts and
be correctly directed. Duplicate endpoint pairs within or across both
route kinds reject, even if the delays differ. Only instantaneous routes
constrain topological order; instantaneous cycles still reject.

Before each valid block, read each route's D-frame history into its
prepared scratch buffer. After all graphs execute, write the corresponding
source samples back into history at the old cursor, then advance by the
actual processed frame count. Thus delayed samples always come from a
previous block, and D does not depend on the block partition. Initial
history is zero. Reset clears history and scratch and restores the cursor;
zero and oversized requests do not change history or timeline. Cached
views and history survive supported ownership moves.

Each delayed route reserves D history frames and max_block_size scratch
frames per channel. At setup reject more than 256 delayed routes or an
aggregate of more than 1,048,576 Sample values (4 MiB of float sample
storage, excluding metadata), with overflow-safe checks before history
allocation. No allocation, locks, dynamic rebinding, graph sub-blocking,
resampling or implicit delay compensation on the processing path.

For mixed fan-in, sum instantaneous sources first, then delayed sources,
each in source graph/port order. The existing instantaneous order and
routed-input ownership contract remain unchanged. The route transports
raw Sample values, including nonfinite data; it is not a limiter or a
gain stage. Feedback stability and output protection are properties of
the complete DSP path, not of this transport. See
[decision 0007](../decisions/0007-explicit-delayed-domain-routes.md).

DomainAudioProcessor resolves qualified buses at setup; duplicate or
routed input bindings reject, duplicate output bindings are allowed.
Bus order is explicit. Clear unbound inputs, transfer valid prefixes,
execute once, copy outputs. EngineAudioProcessor preserves the
single-graph contract. See [core](core.md) for invalid-buffer behavior.
Optional [EventIngress](events-and-control.md) is the exclusive writer
of graph event inputs and drains immediately before DSP.

## Host and driver session

RuntimeHost owns one prepared ExecutionDomain, ProcessingClock,
EventIngress and DomainAudioProcessor. It receives explicit ordered bus
addresses; no stereo or synth assumption and no extra FIFO/thread.
Resolve addresses, queues and diagnostics while setting up. Stable queue
references and graph buffers are owned by the host. Initial queue bindings
are unique per graph input; additional independent producers require
explicit add_event_source before first start.

RuntimeSession<Driver> is noncopyable, scoped and one-shot. The driver
has start(), stop(), synchronous quiescence through its nonthrowing
destructor, and optionally wait() for finite processing. Host and
processor decorators must outlive it. States: prepared, running, stopped,
failed. One running session per host; first start seals setup.
Failed start/stop/wait destroys driver before releasing running state;
success retains stopped diagnostics. A second run needs explicit host
reset and a fresh driver/session. Running is a control-owner lifecycle
flag, not device health. Stop event producers before audio, destroy
borrowers before owner, and release driver before reopening hardware.
All owners must quiesce before reset/destruction; reset combines DSP,
queues and clock. No guaranteed delivery of future events at shutdown.

Diagnostic audio/event views resolve before first start and are read only
on the processing owner or while stopped; event views are read-only by
contract. No direct concurrent read of mutable DSP position or node state.
Use immutable metadata and published clock/snapshots instead.
The single control owner serializes service producers; hardware producers
have distinct queues. See [services](services-and-applications.md).

## Declarative construction

ModuleRegistry and GraphBuilder provide setup-side factories and typed
recipes ([extensions](extensions.md)). DomainDefinition names graphs and
qualified audio routes. DomainBuilder compiles each graph using a common
ProcessSpec and builds the existing ExecutionDomain. First declared graph
is primary; DomainBindings resolves symbolic names into build-scoped
addresses. Require at least one graph. The same domain validation applies.
DomainDefinition.delayed_audio_connections names typed delayed links;
DomainBuilder resolves them with the same boundary bindings. The optional
session root delayed_audio_connections array exposes these typed links;
see [session format](../SESSION_FORMAT.md#delayed-domain-audio-connections).

RuntimeDefinition adds ordered logical audio bus bindings and named
SPSC ingress queues with capacity. RuntimeBuilder returns a stationary
owned host, DomainBindings and borrowed queue pointers. Queue capacity
and compiled port event capacity are independent. Empty bus and queue
lists are valid. Duplicate queue destinations reject at definition
build; explicit additional source binding is a separate host setup
operation. Caller selects driver and manages RuntimeSession. Builders
borrow registries at setup, return independent state, do not mutate a
live graph. No extra execution model.

## Guarantee boundary

| Guaranteed | Not guaranteed |
| --- | --- |
| Serial acyclic same-block audio routing, explicit fixed delayed edges and deterministic fan-in order | Instantaneous cycles, implicit feedback delay, sub-block feedback, automatic stability or intergraph event routing |
| Shared timeline and fixed prepared plan | Multiple physical clocks without explicit bridges |
| Scoped driver ownership and stopped reset | Live mutation, automatic restart/hotplug or universal device lifecycle |
| Prebound queues/views | Thread-safe live diagnostic reads or hard real-time deadline certification |

The serial reference is intentionally retained for future multicore
work; see [decision 0004](../decisions/0004-serial-reference.md).
