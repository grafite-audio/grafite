# GRAFITE architecture

**Status:** accepted architectural direction and first ExecutionDomain
contract; monograph software/hardware validated. Multi-graph ownership
validated; declarative connection validation and topological order
compilation and same-block routing validated by software tests;
monograph hardware regression passed, including 5.5.6 fan-in.
Connected hardware runtime tests and qualitative acoustic listening passed.
**Baseline:** develop, `cb77b93` (2026-10-29).
**Updated:** 2026-12-07 (historical baseline above; current contracts below).

See [roadmap](ROADMAP.md), [development workflow](DEVELOPMENT.md) and
[current checkpoint](STATUS.md).

## Navigation

- [Scope and invariants](#1-scope-and-invariants)
- [Current baseline](#2-current-baseline)
- [Separation of responsibilities](#3-target-separation-of-responsibilities)
- [ExecutionDomain](#4-executiondomain-first-implementation-contract)
- [Multi-graph execution, composition and control](#5-multi-graph-domain-implemented-baseline-and-design-constraints)
- [Platform and application architecture](#6-platform-and-application-architecture)
- [Runtime Host](#62-runtime-host-and-session-lifecycle-5101)
- [Local HTTP v1](#66-local-http-control-protocol-v1-5103)
- [Declarative graph/runtime](#612-declarative-graph-construction-5105d)
- [Future multicore execution](#615-future-multicore-dsp-execution-agreed-2026-12-07)
- [MIDI and processing clock](#617-processing-time-and-ordered-native-midi-510c2)
- [Audio robustness](#618-audio-boundary-robustness-and-output-protection-510c3)
- [Application transport](#619-application-boundaries-and-local-transport-510c4)
- [Portable packaging](#620-portable-package-and-repository-hygiene-510c5)
- [Open decisions](#7-open-decisions)

## 1. Scope and invariants

GRAFITE (General-purpose Real-time Audio Framework) is a modular C++20
framework for real-time and offline DSP. Synthesizers, pedalboards, mixers,
loopers and analysis applications are clients/compositions, not special
cases in the core. The core is platform-independent and licensed
LGPL-3.0-or-later.

- Use the same Node, Graph, buffer and event abstractions for hardware and
  offline processing.
- Separate DSP, execution orchestration, external I/O and application control.
- Represent audio and discrete events separately, with a shared sample
  timeline and block-relative, sample-accurate event offsets.
- Allocate, validate, resolve bindings and prepare state on the non-real-time
  side; do not allocate, block, throw, log or perform file/network I/O in
  the real-time processing path.
- Keep physical devices, logical graphs, execution domains and threads
  distinct; none implies a one-to-one mapping to the others.
- Preserve incremental verification and avoid speculative abstractions.

## 2. Current baseline

```text
Graph -- compile(ProcessSpec) --> CompiledGraph
                                      ^
                                      |
AudioProcessor adapter -----------> Engine
                                      |
                            absolute frame position
```

Graph owns the declarative topology until compilation. Compilation consumes
the graph, checks acyclicity, orders nodes topologically and transfers
ownership to CompiledGraph. CompiledGraph owns nodes, their prepared state,
audio and event storage, external audio ports and resolved runtime bindings.
Its process(frames, frame_position) receives the timeline from its caller.
The current Engine owns one CompiledGraph, advances the frame position and
exposes external audio buffer views. EngineAudioProcessor caches those
views at setup and transfers samples between graph and backend buses.

The current native loopback is:

```text
CoreAudio capture -> SPSC FIFO -> adaptive resampling
                  -> AudioProcessor chain -> Engine / Graph
                  -> CoreAudio playback
```

Capture and playback can have different physical clocks. The FIFO and
resampler bridge that difference outside the DSP core. The playback
callback drives the DSP in the current real-time example. Offline
FileAudioBackend uses the same processing interface. The portable core
does not depend on CoreAudio. Internal event connections and external
graph-level event ports are supported by the graph runtime (5.7.1,
validated); domain-level event routing is not implemented.

## 3. Target separation of responsibilities

| Component | Responsibility |
| --- | --- |
| Node | Prepared DSP state and block processing through ProcessContext |
| Graph | Non-real-time description and validation of one logical graph |
| CompiledGraph | Prepared storage, local bindings and local topological execution |
| ExecutionDomain | Shared sample timeline, execution plan and inter-graph routing |
| Engine | Public execution facade; eventually coordinates domains |
| AudioProcessor and adapters | Transfer between external buses and execution endpoints |
| Native/file backends | Device or file I/O, callback scheduling, external clock adaptation |

Dependency direction: core runtime never imports hardware backends, UI,
IPC or application-specific code. Adapters depend on core and backend
interfaces, not the reverse.

## 4. ExecutionDomain: first implementation contract

The first increment introduces a synchronous, backend-independent,
single-graph domain. It is not a new thread, backend, daemon, or general
task scheduler. It must preserve current observable Engine behavior.

### 4.1 Ownership and configuration

- ExecutionDomain owns exactly one CompiledGraph in the first increment.
  Exclusive ownership transfers at construction, before processing.
- The domain owns the authoritative frame position (initially zero) and
  exposes the graph's ProcessSpec: sample rate, maximum block size and
  event capacity. Do not duplicate independently mutable timing state.
- Engine owns the domain by value in the initial implementation and
  delegates its existing public operations. Keep its current constructor
  accepting CompiledGraph and the existing graph inspection, spec,
  buffer, process, clear and reset interfaces.
- Proposed header: include/grafite/core/execution_domain.hpp, in namespace
  grafite. Exact signatures can be refined during implementation while
  retaining the behavior below. No new public multi-domain API yet.
- Preserve the current move-only semantics and the validity of views into
  transferred graph storage. Moving an object referenced by an active
  adapter remains forbidden. Destruction or replacement of storage
  invalidates its views.

### 4.2 Processing and timeline

- A caller (hardware adapter or offline driver) supplies the block size
  and drives process(frames); the domain creates no threads.
- The legal range is 0 through spec().max_block_size. Preserve the existing
  precondition/assertion contract; invalid sizes must not reach a callback
  through a correctly configured adapter.
- A zero-frame process is a no-op: no nodes run, no buffers change and
  frame position does not advance. Clearing zero frames is also a no-op.
- For a nonzero block, call CompiledGraph::process(frames, frame_position)
  exactly once, then advance the position by frames exactly once.
  Variable block sizes and an empty graph are supported.
- The same position denotes the first sample for all nodes in the block.
  No independent graph counters or conversion from wall-clock time.
- The caller clears external inputs before filling each block unless it
  writes every valid sample. The domain does not silently clear them
  inside process(). Only the first frames samples are meaningful.
- Output buffers are available immediately after processing; no extra
  block buffer, copy, queue or scheduling delay is introduced by this
  refactoring.

### 4.3 Buffers and lifecycle

- CompiledGraph retains ownership of audio/event storage and node state.
  ExecutionDomain does not duplicate graph buffers.
- Preserve writable input and read-only output views. Port resolution
  remains a setup operation that may throw; no lookups or allocation in
  process() or clear_audio_inputs().
- An unconnected input/output retains existing silence semantics.
- reset() propagates to nodes, resets the timeline to zero and preserves
  storage addresses and cached views. It does not implicitly clear
  external inputs; preserve the existing reset contract.
- Construction, setup, reset, moves and destruction are serialized by
  the caller and must not race with processing. Reading mutable runtime
  state concurrently is not supported by the initial contract.
- Node process implementations must independently honor real-time rules.
  No promise of hot swapping, lock-free control, or thread-safe inspection
  is introduced by this increment.

### 4.4 Acceptance criteria

All existing tests and examples must compile unchanged. Add direct domain
tests for initial state/spec, timeline and ProcessContext, variable blocks,
zero frames, reset, empty graph and external audio I/O including silence
and cached-view stability across supported moves. Verify Engine delegation
through existing regression tests. No changes to backend interfaces,
CoreAudio/FIFO/resampler behavior or offline WAV output are required.

Run CMake and the complete CTest suite, then repeat the established
CoreAudio Engine loopback on macOS and inspect callback diagnostics.
There must be no new errors, underflows/overflows or lost frames after
startup under the validated test configuration. Do not claim a new
latency or hard real-time guarantee without measurement.

## 5. Multi-graph domain (implemented baseline and design constraints)

A domain represents graphs sharing one logical sample clock and compatible
block processing configuration. Initially require equal sample rates and
a compatible block-size contract; select a common supported maximum before
processing. Per-graph event capacity need not be globally identical.
Domain IDs and graph/port addressing must be unambiguous: graph-local port
IDs alone cannot identify cross-graph endpoints.

Prepare a domain-level execution plan off the audio thread, with validation,
resolved bindings and preallocated routing/mixing resources. For a block
starting at F with N frames, every graph executes against (F, N).
Advance the domain timeline once, not once per graph.

```text
Graph A (synth) -----+
                     +--> Graph C (mix) --> Graph D (master)
Graph B (effects) ---+
```

A downstream graph consumes upstream output from the same block where
dependencies allow. A copy or mix does not imply a block delay. Initial
implementation may use preallocated transfers; zero-copy routing is an
optimization, not a requirement. Multiple contributors require explicit,
deterministic mixing semantics; never silently overwrite an earlier
contributor. Clear routing destinations at the correct point, before
writing/mixing; do not clear them after upstream transfer.

Initially schedule whole graphs in a deterministic topological order and
reject cyclic graph dependencies. A graph-level cycle may still represent
an acyclic expanded node topology; supporting that case would require
finer-grained scheduling/composition and is deferred. Feedback requires an
explicit causal delay and a separately defined scheduling contract. Do not
silently add a one-block delay. External event ports and cross-graph event
routing/ordering are separate future work; preserve sample offsets.

The initial scheduler is serial. Logical independence does not require
parallel processing. Parallel execution, graph mutation, immutable plan
publication, reclamation and multiple physical execution clocks require
separate designs and tests. Cross-domain signals may require explicit
buffering, resampling, timestamp translation or latency; the same-block
guarantee applies only to compatible acyclic paths within one domain.

### 5.1 Multi-graph ownership increment

The first multi-graph increment supports independent graphs before
introducing inter-graph dependencies or routing. This increment has
passed local software tests and monograph hardware regression.

- Introduce a strongly typed DomainGraphId, scoped to one domain.
  Reserve zero as invalid. Assign positive IDs in registration order,
  starting at one for the primary graph; no ID reuse or removal in this
  fixed-membership increment. IDs are not persistent application IDs or
  globally unique identifiers.
- Qualify graph-level audio input and output addresses with DomainGraphId
  and the corresponding GraphAudioInputId or GraphAudioOutputId.
  Existing node and graph-port IDs remain local. Address resolution is
  a setup operation; reject unknown graph or port identifiers.
- Retain the single-graph constructor, including noexcept. The
  representation is the existing inline primary CompiledGraph
  plus a vector of additional CompiledGraphs, all transferred at
  construction. The monograph path must not allocate a new container
  for its single graph. A multi-graph constructor may validate and throw.
  No public add/remove or replacement operations yet.
- For this first increment require identical sample rates and maximum
  block sizes for all member graphs. Event capacity may differ per
  graph. A later plan may negotiate a smaller common block maximum;
  do not implement negotiation now.
- Existing unqualified graph(), spec() and audio port accessors remain
  primary-graph compatibility operations. In particular spec() exposes
  the primary graph's event capacity, not a domain-wide event limit.
  Qualified inspection and bus lookup identify a specific graph.
  domain_io.hpp declares the typed addresses. graph(DomainGraphId),
  graph_count(), qualified_audio_input_buffer(address) and
  qualified_audio_output_buffer(address) expose membership and lookup.
  Distinct qualified lookup names avoid ambiguity with existing braced
  graph-local port arguments.
  Engine remains a single-graph facade in this increment; do not
  introduce a multi-graph Engine constructor or change existing callers.
- clear_audio_inputs(frames) clears every member graph before external
  input is written. process(frames) calls every member exactly once in
  registration order using the same starting frame position and block
  size. Advance the domain timeline once at the end. reset() propagates
  to every graph and resets the common timeline; zero-frame processing
  remains a no-op. No runtime ID resolution, structural mutation,
  additional audio storage or thread creation.
- Preserve graph-owned buffer storage and cached-view validity across
  supported moves and reset. Graph IDs are local to the receiving
  domain; no cross-domain lookup is implied by numeric equality.

Acceptance tests: independent graphs with distinct DSP state,
equal local port IDs addressed separately, shared timeline for variable
blocks, zero-frame no-op, reset of every graph, unknown ID rejection,
sample-rate and maximum-block-size mismatch rejection, differing event
capacities, and cached-view stability across supported moves. Preserve
all existing Engine and monograph tests. Registration order is a
temporary deterministic schedule, not the final topological scheduler.

After this increment is validated, introduce a non-real-time compiled
routing plan and graph dependencies. A graph output may feed multiple
destinations, and each destination must have explicit summation or
single-source semantics. A graph-level topological sort must reject
cycles before real-time processing begins. Keep this work separate from
the ownership increment.

### 5.2 Declarative audio connections (increment 5.5.3)

DomainAudioConnection contains a DomainAudioOutputAddress source and a
DomainAudioInputAddress destination. This describes a dependency, not an
installed route. The setup-only validate_domain_audio_connections()
function accepts a const ExecutionDomain and a span of descriptors. It
uses read-only CompiledGraph::audio_ports() metadata and verifies:

- both graph IDs and their corresponding directed external ports exist;
- source and destination graphs differ;
- channel counts match exactly (no implicit conversion);
- each destination input has at most one source, rejecting duplicates
  as well as fan-in in 5.5.3 (superseded by section 5.5). Fan-out and
  distinct inputs of one graph are valid.

Unconnected output ports may supply silence. Empty connection sets are
valid. Failure throws std::invalid_argument without changing the domain.
No descriptor or buffer binding is retained by this standalone validator.
The validator does not
check multi-graph cycles: this is the responsibility of the
topological order compiler described below. Passing local checks does not make a set
executable. The connected constructor described in section 5.4 performs
both structural and cycle checks before installing its plan.

Explicit mixing was deferred in 5.5.3 rather than allowing accidental
overwrite or summation. Section 5.5 defines the subsequent mixing
contract and preserves exclusive internally routed inputs.

### 5.3 Topological execution-order compilation (increment 5.5.4)

compile_domain_execution_order() in domain_execution_plan.hpp accepts a
const ExecutionDomain and a span of DomainAudioConnection descriptors.
It first invokes the structural validator, then builds an adjacency list
and incoming-edge counts indexed by registration ID minus one. Kahn's
algorithm emits graph IDs; a minimum-ID priority queue breaks ties among
ready graphs. Descriptor order does not affect the result. Every member
appears exactly once, including isolated graphs. Multiple distinct port
connections between the same pair of graphs contribute separate edges
and decrement the corresponding count once per edge.

If fewer graphs can be emitted than the registered count, the dependency
set contains a cycle and compilation throws std::invalid_argument.
Self-edges and other structural violations are rejected earlier by the
validator. IDs do not change when a different order is compiled.

All allocations, validation and sorting occur during non-real-time
setup. The result is a vector of domain-local graph IDs, not an installed
runtime plan or a portable identifier set. It contains no graph pointers
or buffer views and does not change processing state. The standalone compiler does not install its result. The connected
constructor binds order and transfer operations together (section 5.4).

### 5.4 Installed execution plan and same-block routing (5.5.5)

The connected ExecutionDomain constructor accepts a primary CompiledGraph,
a vector of additional CompiledGraphs and a span of DomainAudioConnection.
It transfers graph ownership, validates compatible specs, compiles the
topological order and resolves all source/destination audio buffer views
before returning. Failure destroys the transferred graphs; no partially
configured domain escapes. The descriptor span need not outlive setup.
The public standalone validators remain available; their implementation
is shared via core/detail/domain_plan_compiler.hpp to avoid cyclic
header dependencies.

The runtime plan is a vector of steps in topological order, each holding
a validated registration index and its incoming audio transfers. Each
transfer caches a read-only source view and writable destination view.
For each nonzero block:

1. The caller clears inputs and fills only externally supplied inputs.
2. Before each graph executes, copy exactly frames samples per channel
   from every incoming source into its destination buffer.
3. Execute the graph at the shared starting frame position.
4. Advance the domain timeline once, after all graphs.

An input with an internal route has one exclusive source. Public writable
input lookup (qualified or primary) rejects routed inputs. Callers must
not write such inputs via views obtained before graph ownership transfer.
No external contribution is mixed into a routed input in this increment.
The transfer overwrites the valid prefix, including silence, on every
block; it does not depend on the caller clearing the routed destination.
Unrouted inputs retain the existing clear/fill contract. Fan-out is
allowed; multiple sources to one input were rejected in 5.5.5
(superseded by section 5.5). No implicit
channel conversion, gain, clipping, additional sample buffer or block
delay is introduced.

Cached views refer to graph-owned allocations and survive supported
domain moves and reset. Graph objects themselves can move, so steps
store registration indices rather than object addresses. No descriptor
lookup, allocation, sorting, exception or dynamic topology change occurs
in process(). The no-connection path retains registration-order
execution and does not allocate a plan. The single-graph constructor
remains noexcept. Engine still exposes the original single-graph API;
hardware integration of connected domains is deferred.

### 5.5 Deterministic inter-graph fan-in (5.5.6)

This increment extends the installed routing contract in sections 5.2
and 5.4. Distinct qualified output addresses may connect to the same
input; only an identical source/destination address pair is a duplicate.
Different output ports are distinct contributors even if they expose
the same storage. Endpoint, channel-count, self-edge and cycle checks
remain unchanged. Kahn's algorithm still counts every distinct edge.

Each routed destination receives the channel-wise, sample-wise sum of
its internal sources at unity gain in Sample precision. The plan sorts
connections by destination graph/port and then source graph/port ID at
setup. The first transfer copies the valid prefix; subsequent transfers
accumulate into it. No explicit initial zeroing, normalization, clipping,
gain coefficient, implicit channel conversion, intermediate audio
storage or extra block delay is introduced. Descriptor permutations
do not affect accumulation order for fixed IDs; cross-platform bitwise
reproducibility is not promised.

Routed inputs remain exclusive to the domain. External inputs must use
separate unrouted ports. The existing clear_audio_inputs() contract
remains unchanged, but routed samples never depend on that clearing.
Zero blocks, variable block sizes, reset, moves, cached views and the
single-source copy path retain their previous semantics. The mixing
operation is stateless and uses only prebound views and a setup-time
copy/accumulate flag on the real-time path.

This is domain routing, not a DSP Mixer node or a change to graph-local
node connections. Per-route gains, automation and dynamic routing are
deferred. See STATUS.md for validation state.

### 5.6 Backend adapter and connected loopback (5.5.7)

DomainAudioProcessor implements AudioProcessor with a non-owning,
stationary ExecutionDomain reference and setup-resolved qualified
input/output views. Backend bus order is explicit; duplicate input
bindings and routed input bindings are rejected. Unbound external
inputs are silent after clearing. The adapter copies the valid prefix,
executes the domain once and copies outputs; zero frames do nothing.
EngineAudioProcessor and Engine remain compatible and unchanged
in behavior.

The native loopback has an opt-in --multigraph mode with registration
order master (1), branches (2, 3), source (4). Scheduling is
4, 2, 3, 1. Branch gains 0.25 and 0.75 sum into the master,
whose default gain is 0.02, matching the original nominal output level.
Both loopback modes accept a configurable gain for listening tests.
Capture, FIFO, resampling, playback and monitoring are shared with
the monograph example. The example reports the domain timeline after
playback stops and checks it against final requested output frames.
Connected hardware runtime tests (30 s and 600 s) passed with exact
frame accounting. Qualitative acoustic listening passed after adding
configurable gain and example-local output level diagnostics.
See STATUS.md for validation scope and outstanding latency measurement.

### 5.7 Native backend contracts (milestone 5.6.7)

The portable data-plane contracts are AudioProcessor and AudioInputSink.
AudioStreamSpec describes one logical client stream: sample rate,
channels and maximum client processing or transfer block size.
CoreAudio input/output, ALSA capture/playback and FileAudioBackend
expose stream_spec() by value. For ALSA processor mode and capture,
the effective maximum is min(requested DSP block, applied PCM period);
precomputed playback reports the period-sized transfer cap. CoreAudio
renders each complete native input slice into a preallocated buffer,
then dispatches bounded client blocks. Output rendering splits large
callbacks into bounded processing blocks. Its client
stream format is checked during setup. Neither the reported block cap
nor the client sample rate establishes the hardware period, physical
clock or end-to-end latency. Device selection, native PCM negotiation,
buffering and diagnostics remain specific to each backend.

| Contract | CoreAudio | ALSA | File |
| --- | --- | --- | --- |
| Scheduling | OS callback | PCM worker | Caller thread |
| Lifetime | start/stop, restartable | finite one-shot, start/wait/stop | synchronous run to EOF |
| DSP-facing layout | planar Float32 | planar Float32 | planar Float32 |
| Diagnostic access | atomic snapshots | after join, selected atomic flags | offline |
| Hardware ownership | AudioUnit | ALSA PCM | none |

Lifecycle and teardown are control-side operations. Borrowed processing
targets outlive active backends. Do not equate ALSA transfer completion
with drain completion or CoreAudio stop. Do not force file I/O into a
native streaming lifecycle. No abstract AudioBackend base or generic
device-ID scheme is introduced yet. A common configuration descriptor
does not imply interchangeable start/stop semantics.

#### 5.7.1 Header organization and lifecycle details

Portable contracts, adapters, FIFO, routing, SRC and WAV utilities
remain in include/grafite/io. Concrete public backend declarations
are organized under include/grafite/backend/{coreaudio,alsa,file}.
Native ALSA implementation files remain under src/backend/alsa;
CoreAudio and file drivers remain header-defined for now. Namespaces,
class names, signatures, CMake targets and optional platform dependencies
are unchanged. Legacy CoreAudio/file io headers and bare ALSA headers
forward to the canonical public headers. The existing ALSA target still
exports its source include directory for compatibility. No install or
export contract is introduced here. The unused generic backend stubs
are not part of an implemented abstraction.

CoreAudio start/stop are control-thread operations; a successful stop
quiesces callbacks, not a drain promise. Repeated start while running
and stop while stopped are no-ops; an existing unit can be restarted.
Its diagnostic counters are cumulative over the object's lifetime.
ALSA capture/playback are finite one-shot objects; wait joins a
started worker without cancellation, stop requests cancellation and
joins, and stop before start makes subsequent start invalid. Neither
wait nor the transfer_finished flag is a general running-state API.
Inspect full diagnostics only after join; playback can drain on
natural completion, while cancellation discards queued audio.
FileAudioBackend runs synchronously to EOF using its reader state;
no native lifecycle or general rewind/restart contract is implied.

These semantics are documented, not newly unified. A future native
stream lifecycle API should be driven by continuous ALSA streaming,
actual application requirements and explicit error/recovery contracts.

### 5.8 Hierarchical graph composition (milestone 5.7)

The goal is to represent a reusable graph as one ordinary processing
node, without conflating encapsulation with ExecutionDomain scheduling.
The first implementation uses nested CompiledGraph instances rather
than compile-time flattening. Each compiled child owns its nodes,
buffers and bindings. The parent sees only the child's declared
boundary ports; child node/port identifiers remain local. No new
thread, backend, clock, Engine or ExecutionDomain is required.

#### 5.8.1 Graph event boundaries (5.7.1)

GraphEventInputId and GraphEventOutputId are distinct from audio IDs
and from each other. GraphEventPort descriptors have a direction and
nonempty name unique within each event direction; audio/event names
may coincide. All graph boundary IDs share the graph-local allocator.
External event connections mirror audio: one source per node input
(internal or external), one source per external output, fan-out
allowed, invalid endpoints rejected at setup. Internal audio and
event edges both participate in existing topological sorting.

Each external event input has fixed-capacity storage sized by
ProcessSpec::max_events_per_port. Resolve its mutable EventBufferView
during setup; clear it before filling each nonzero block. The caller
is responsible for valid block-relative frame offsets and observes
push() returning false on capacity exhaustion. No implicit sorting,
merging, filtering or time translation. process() does not discard
supplied inputs. Outputs reference the producing node's EventBuffer
(or immutable empty storage when unconnected). Resolve a const buffer
reference at setup and obtain a fresh view after processing: a const
view captures size at creation, unlike a mutable view. Storage and
references survive ownership-transferring moves. No allocation or
structural lookup during processing. A zero-frame process is a no-op;
output event buffers are cleared by their producer's next nonzero
processing block. Reset retains the existing graph state-reset
semantics; external inputs are cleared by the caller before reuse.

Engine/domain event injection is extended in section 5.9; inter-graph
event routing remains separate. Existing audio scheduling is unchanged.

#### 5.8.2 Composite node (5.7.2, locally validated)

A CompositeNode exposes the child graph's audio and event interfaces
in declaration order within each typed direction. Structural ports
are declared at construction and never mutated during prepare/process.
Graph is nonmovable and compilation consumes its nodes: use an owned
graph construction recipe/factory returning a fresh graph for preparation,
not an attempt to recompile a consumed graph. Derive and freeze the
boundary schema at construction; a new preparation must reproduce
that schema (type, direction, order, name and audio channel count).
Graph-local numeric IDs and cross-direction declaration order need
not be shared across instances. CompositeNode::GraphFactory is a
std::function<std::unique_ptr<Graph>()>; it must be copyable and
return a nonnull independently owned graph. It runs once at construction
for schema discovery (that graph is discarded), and on each prepare.
Captured configuration must remain valid for the node lifetime.
Separate instances own independent DSP state. Reprepare is control-side,
builds a replacement runtime before publishing it, and retains the
previous prepared runtime if factory, schema validation, compilation
or binding setup fails. A successful reprepare starts fresh child
state. Do not retain borrowed child references across preparation.

Compile the child with the parent's full ProcessSpec, including
event capacity. Resolve boundary bindings during prepare. On each
nonzero block copy only valid audio samples and event sequences into
child inputs, run child.process(frames, frame_position), then copy
audio outputs and event sequences into parent outputs. Event offsets
and order are preserved; under the valid parent context contract
equal per-port capacities suffice for the copies. Handle silence,
empty events, variable blocks and repeated reset/prepare. Do not
cache a ProcessContext or a const event view across calls. No
allocation, structural lookup, locks or extra block of latency in
process(); boundary copies are explicit bounded work, not zero-copy.
Child reset propagates; no separate timeline is maintained. A zero-frame
call is a no-op, including before prepare; reset before prepare is safe.
Nonzero calls require a prepared node and matching context, as with
other nodes. The bounded event-copy capacity invariant is asserted
in Debug. Independent real-time allocation instrumentation is pending.

Arbitrary finite nested ownership is allowed; recursive factory
construction is not supported. The parent scheduler treats the
composite as an indivisible vertex: cycles at that boundary remain
rejected even when a flattened dependency graph might be acyclic.
Flattening, aliasing boundary buffers, feedback/delay scheduling,
serialization, parameter exposure and live topology replacement
remain separate future design tasks.

Acceptance: audio/event ports and mixed processing; same-block
numerical equivalence to a flat graph; nested composites; multiple
instances; variable and zero blocks; correct absolute timeline
and event offsets; reset/reprepare and schema rejection; unconnected
ports; moves of the containing compiled graph; regressions through
Engine and ExecutionDomain. Test allocation behavior or explicitly
record that instrumentation remains pending. Do not change backend
defaults or introduce application-specific dependencies.

### 5.9 Control plane and external event ingress (milestone 5.8)

Separate non-real-time configuration, parameter addressing and state
inspection from the real-time event/data plane. Frontends and native
MIDI producers must not mutate DSP nodes or graph buffers concurrently.
The domain sample timeline is authoritative; external clock mapping
is a separate service, not an implicit property of the event queue.
Parameter descriptors and scalar events are defined below. Smoothing and
state publication remain separate from the generic control API.

#### 5.9.1 Absolute-frame event ingress (locally validated)

Engine and ExecutionDomain expose setup-resolved event input views
and output buffer references, mirroring CompiledGraph; qualified
DomainEventInputAddress and DomainEventOutputAddress select a member
graph. Direct synchronous access is caller-serialized. Clear inputs
before each nonzero block; process() does not clear supplied events.
Output references remain graph-owned; obtain a fresh const view
after each block. Inter-graph event routing is not introduced here.

ScheduledEventQueue owns a fixed-capacity SPSC ring. Each queue has
one producer and one consumer; atomic index publication uses acquire/
release ordering and lock-free atomics. Setup allocates storage;
submit and drain allocate nothing. The producer supplies an absolute
FrameIndex, independent of Event's original block offset. Accepted
timestamps must be nondecreasing until reset; equal timestamps preserve
submission order. Invalid, out-of-order and full submissions are
explicitly rejected, with no overwrite or timestamp advance.
Multi-producer merging and arbitrary-order scheduling are not provided.

The consumer snapshots the published write index at block ingress,
so work is bounded by the queue capacity even if the producer is active.
For a nonzero block starting at b with N frames, timestamps in
[b,b+N) become offsets timestamp-b. End-boundary and future events
stay queued. Late events are clamped to offset zero and counted.
Excess due events beyond the graph port capacity are dropped and
counted, not silently shifted to another block. The producer must
handle rejected submissions; application-specific recovery (e.g.
MIDI note-off loss) is not automatic. Statistics are consumer-owned
and read only when both threads are stopped. Zero blocks change
nothing. Reset requires both threads quiescent; it discards pending
events, diagnostics and the producer timestamp watermark.

EventIngress owns one queue per selected Engine or domain input,
resolves all bindings during setup, rejects duplicate destinations
and exposes stable queue references. The bound owner and ingress
must remain stationary and alive. Before each nonzero block the
consumer clears all external event inputs, including unbound ports,
then drains each queue. The ingress is the exclusive event-input
writer when attached. Existing EngineAudioProcessor and
DomainAudioProcessor accept an optional borrowed EventIngress
matching their owner, and invoke it immediately before DSP.
Without ingress, event inputs remain caller-managed. Backends and
AudioProcessor signatures are unchanged; no new runtime thread.
Call ingress.reset() as well as owner.reset() when restarting
a timeline, while all producers and consumers are stopped.

An event is sample-accurate if submitted in time for the block
snapshot and processed by a node respecting its offset. The API
initially accepted absolute frames only; section 5.9.3 adds optional
processing-clock publication and nominal-rate mapping. Native clock
synchronization, bounded multi-source merging and external state
publication remain subsequent work. Independent allocation
and race instrumentation are still pending.

#### 5.9.2 Scalar parameter model (5.8.2, locally validated)

A ParameterId is a nonzero stable uint32 identifier scoped to one
event input, not a global ID, NodeId or dense storage index. A
ParameterDescriptor provides ID, stable key, presentation label, unit,
finite minimum/maximum and default. Values use the declared unit
rather than an implicit normalized range. IDs and keys are unique
within an input; distinct inputs/instances may reuse them. Reject
invalid descriptors at setup and out-of-range updates at the receiver;
do not silently clip. Initial scope is continuous scalar values.
Discrete/enumerated parameters, display curves, modulation and
parameter ramps/smoothing require their own contracts.

Node::parameter_descriptors(EventInputIndex) exposes immutable
metadata, default empty. ParameterBank is optional node-owned
storage for one event input, with fixed descriptors and dense values.
Construction validates and allocates; apply() uses a bounded local
ID scan, not graph lookup. Mutable values belong to the processing
thread; do not read them concurrently. Reset restores declared
defaults. Nodes control when an update takes effect within a block.

ParameterEvent carries a 32-bit ID and binary64 value in the
existing fixed-size Event payload (12 little-endian bytes).
Nonfinite values and zero IDs cannot be constructed as valid
parameter events. The payload representation is internal, not an
IPC or persistent serialization protocol. EventIngress supplies the
absolute-frame scheduling already defined in 5.9.1. On-time events
are applied before rendering the addressed sample; equal offsets
retain stream order, with the last valid update winning for the
same parameter. Nodes receive events in nondecreasing offset order;
direct writers/internal producers must preserve that order. No
automatic smoothing or cross-thread mutable state publication.

Graph::expose_parameter declares public metadata on an existing
external event input, preserved in CompiledGraph::parameters().
The declaration does not create routing or prove that arbitrary
DSP receivers honor its semantics. The graph author connects
compatible consumers or a translator; intentional fan-out can
broadcast an ID to compatible receivers. CompositeNode derives
its public parameter metadata only from explicit graph exposure,
mapped to typed event-input indices. Unexposed metadata stays private
(not an access-control boundary); no automatic ID remapping.
Reprepare requires identical per-input descriptor schema (including
defaults), independent of graph-local numeric port IDs.

An external control address is graph/event input plus ParameterId
(domain-qualified when applicable). A frontend resolves these at
setup and submits events through the appropriate queue; no direct
Node pointer or shared mutable parameter memory. A node may expose
different banks on different event inputs. Multiple producers for
one queue remain unsupported.

The reference dsp::GainNode uses a multichannel audio input/output
and one parameter event input, with a linear amplitude ratio in
[0,4], configurable default and immediate sample-accurate steps.
This is not yet a full DSP library or a smoothed production gain.
No changes to backend or scheduling contracts are required.

#### 5.9.3 Processing clock and timed MIDI input (5.8.3a, validated on macOS and CI)

ProcessingClock is an opt-in, single-writer, multi-reader observation
of the DSP timeline. EventIngress attaches one borrowed clock with
the same sample rate as its Engine/domain and publishes a pair of
monotonic nanoseconds and block-start FrameIndex immediately before
draining events. No clock call for unbound ingress or zero blocks.
The ordinary adapter path uses process-local steady_clock; drivers
may supply an explicit timestamp in a consistent shared timebase.
The steady_clock call's real-time behavior is platform-dependent.
Reset invalidates the observation while all threads are stopped.

The pair is published with lock-free atomic fields and an odd/even
sequence, using sequential consistency for coherent bounded reads.
A reader never spins: no snapshot before publication or if concurrent
publication overlaps the attempt. The clock must outlive all readers
and its single publisher. Never read a mutable Engine/domain position
directly from a producer.

Map timestamp t from anchor (t0,f0) using
f = f0 + round((t-t0)*sample_rate/1e9) + lead_frames.
Use checked frame arithmetic and a configurable maximum timestamp
distance (default one second). Reject unrepresentable times or missing
observations. The explicit lead is scheduling lookahead, typically
at least one maximum DSP block for initial live tests, not a
guarantee against late arrivals. The queue retains its existing
late/overflow rules; nominal-rate reanchoring may produce a
nonmonotonic estimate, rejected by the queue rather than silently
reordered. Timestamp distance bounds extrapolation, not actual
snapshot age or device clock accuracy.

TimedMidiInput is a portable producer-side adapter for complete
MIDI 1.0 short messages (channel voice and supported system
common/realtime messages). It checks status/length/data bytes,
maps the supplied monotonic timestamp, and submits the existing
MidiEvent to a ScheduledEventQueue. Missing/busy clock, invalid
message, out-of-range time, full queue and out-of-order timestamp
are explicit results. Native packet parsing, running status,
SysEx, MIDI 2.0, device enumeration and callback lifecycle are
not implemented by this adapter.

The observed time is DSP ingress, not DAC presentation time.
No calibrated clock-rate estimation, hardware timestamp conversion,
or physical latency compensation is claimed. Native CoreMIDI and
ALSA Sequencer adapters must establish their own timestamp conversion
and producer serialization (or use arrival time as an explicitly
documented fallback). Live sample accuracy must be characterized
separately. No changes to native backend signatures or DSP scheduling.

#### 5.9.4 Native CoreMIDI input (5.8.3b, locally validated on macOS)

One selected CoreMIDI source per backend session; no hotplug, reconnect,
multi-producer merging or MIDI output. The optional grafite_coremidi
target uses the legacy MIDI 1.0 packet block API deliberately; MIDI 2.0
UMP and SysEx delivery are outside scope. Enumerate source endpoint
handles and display names on the control side. Handles are not persistent
device identities. Connect immediately during construction, stop once,
then destroy; construct a new session for another source. Setup failures
unwind acquired resources. The borrowed TimedMidiInput and its clock and
queue must outlive stop; no other producer may submit to the same queue.

The native callback owns its state through the copied CoreMIDI block.
A lock-free one-shot admission gate accepts at most one callback at a
time; overlapping callbacks are rejected and counted by list/packet, not
estimated message counts. No locks, spinning, allocation or logging in
the callback. Shutdown closes admission, waits for an admitted callback
on the control thread, disconnects and disposes port/client. Late blocks
cannot touch borrowed input after the gate closes. Cleanup failures are
counted; no hard bound on native disposal or callback duration is claimed.
Read producer statistics after stop, consumer statistics after both
threads stop. No reset of the caller's queue or processing clock.

Packet decoding accepts complete channel voice and supported system
common/realtime messages, including multiple messages per packet and
interleaved realtime bytes. Running status and split short messages
are not supported by the native packet contract. Skip SysEx bytes,
count orphan continuation data and malformed statuses/truncation; no
variable-length allocation. Distinct messages use their packet timestamp,
not invented inter-message timing. Native Mach ticks are converted
relative to a bracketed steady-clock arrival observation with the
Mach timebase ratio. Zero or unrepresentable timestamps fall back
explicitly to arrival; extrapolation and queue rejections remain the
TimedMidiInput policy. This is still nominal processing-time mapping,
not calibrated hardware presentation time. Late clamping and destination
drops are counted by ScheduledEventQueue; no automatic note-loss recovery.

The example uses a paced event-only Engine relay and real MIDI input,
not a physical audio presentation clock. Hardware-independent tests
exercise decoding, timestamp conversion, admission and queue delivery.
A successful macOS keyboard monitor run is recorded in STATUS.md.
Physical audio timing, reconnect and broader lifecycle stress testing
remain open.

#### 5.9.5 First reusable synthesis nodes (locally validated on macOS)

Use existing mono audio buffers for sampled control signals: frequency
in Hz, binary gate, amplitude ratio in [0,1]. No separate CV port kind,
parameter API changes or automatic unit conversion. The graph author
connects compatible meanings. Control signals are generated at every
sample, allowing existing same-block audio routing to preserve event
offsets without secondary event queues or event fan-out.

MidiNoteController selects one MIDI channel (zero-based in the API).
A fixed 128-note ordered set implements last-held-note priority; repeated
note-on refreshes priority and velocity, not a second held instance.
Note On velocity zero and Note Off release a note; CC123 clears all
held notes. Restore the most recent remaining held note on release.
Overlaps remain legato (no gate retrigger). Retain pitch and velocity
after final release. Equal-offset events are applied in order before
emitting the three sampled outputs. No sustain, pitch bend, per-note
channel merging, MIDI all-sound-off or polyphony yet.

OscillatorNode is a phase-continuous sine generator with mono frequency
input and N identical output channels. Render before advancing phase;
reset sets phase zero. Invalid or above-Nyquist frequency silences and
freezes phase, zero freezes phase. EnvelopeNode is an N-channel
ADSR-controlled amplifier with separate mono gate and amplitude inputs.
ADSR times in seconds are setup configuration, rounded to samples;
sustain is a ratio. Rising/falling gate attacks/releases from current
level, a nonzero N-sample stage reaches target on sample N, zero-duration
stages collapse when entered. Positive gate overlap does not retrigger.
Amplitude changes are immediate (including legato velocity changes);
no velocity smoothing. Invalid amplitude is zero. No allocations or
cross-thread state mutation in node process methods.

The example-local connect_monophonic_voice wires controller, oscillator,
envelope and GainNode to stereo. The native grafite_coremidi_synth uses
real CoreAudio processing-clock publication, a 1536-frame lookahead at
48 kHz, and one CoreMIDI producer. Start audio and observe its clock
before connecting MIDI; disconnect MIDI before stopping audio. Meter
only on the audio thread, inspect after stop. This is the first audible
integration experiment, not a calibrated latency measurement or a full
instrument API. Physical latency, lost-note recovery, shutdown while a
note is held, smoothing and broader musical controls remain open.

#### 5.9.6 Multi-waveform oscillator (locally validated on macOS)

OscillatorNode preserves its original sine default and mono frequency
input. An immutable setup waveform selects sine, triangle, rising saw
or 50% square. Render before advancing phase. Use local polynomial
band-edge corrections (PolyBLEP for step discontinuities, integrated
PolyBLEP/PolyBLAMP for slope discontinuities) at the instantaneous
normalized frequency. Corrections approximate bandlimiting, especially
under rapid modulation; no claim of alias-free output. Zero frequency
freezes phase and evaluates the uncorrected shape; invalid frequencies
silence and freeze phase. Output channels are identical. No new
parameters, ports, allocations or platform dependencies. Waveform
switching during playback, pulse width, oversampling and oscillator
sync are separate features. Example startup timing is control-thread
wall duration for individual initialization stages, not physical
MIDI-to-audio latency.

#### 5.9.7 TPT state variable filter (locally validated on macOS)

StateVariableFilterNode uses two trapezoidal integrator states per
audio channel with shared coefficients. Setup selects lowpass,
highpass, bandpass or notch; no mode switching. Audio port 0 is the
multichannel signal; mono ports 1 and 2 add cutoff (Hz) and Q to
the scalar parameters on event input 0. Unconnected CV ports resolve
to silence. Parameter IDs cutoff=1 and q=2, with base range 5..20000 Hz
and 0.1..10. Effective cutoff clamped to min(20000, 0.45*sample_rate)
and Q clamped to the base range. Nonfinite modulation treated as zero;
nonfinite input resets only the affected channel and yields zero.
Apply events before each sample; update coefficients only on a change
without resetting integrator state. No allocation, clipping, smoothing,
nonlinear saturation or gain compensation. Bandpass is unnormalized
(gain Q at cutoff); other modes may also exhibit resonant amplification.
A finite output guard handles pathological values, not a limiter.
Extreme time-varying controls are not certified stable for all inputs.

Example optionally inserts filter between oscillator and envelope.
Filter controls remain static in the native example; CV and parameter
event modulation tested in portable graphs. Existing synth without
filter is unchanged. Future modular LFO/envelope sources may connect
directly to these sampled modulation ports.

#### 5.9.8 Modular modulation (locally validated on macOS)

AdsrState provides the same sample-domain stage machine to AdsrNode
and the existing EnvelopeNode wrapper. AdsrNode emits mono [0,1]
from mono gate; no velocity or audio processing. VcaNode accepts an
N-channel signal and mono gain [0,4]; zero/invalid gain silences
output, positive gain multiplies samples without smoothing or clipping.
ControlMathNode emits bias + scale * (a + b or a * b) for mono inputs;
unconnected ports are zero. Nonfinite/nonrepresentable results are
zero. No implicit unit conversion or modulation mixing.

LfoNode emits bipolar sine, free-running from phase zero on reset;
rate is ParameterBank rate=1 in [0,100] Hz, effective Nyquist limit,
sample-offset changes preserve phase. Render then advance. Depth,
offset, summation and multiplication are separate graph operators.
All allocations occur in setup; no new port kind or core scheduler
changes. ADSR configuration and control-math scale/bias remain static.

The example graph replaces combined envelope/VCA with separate
AdsrNode, velocity product and VcaNode. Presets: vibrato 5 Hz,
frequency ratio 1 +/- 0.02; tremolo 4 Hz, amplitude ratio 0.2..1;
wah 2 Hz, cutoff additive +/- 0.8*base cutoff (filter required);
all combines these. They are demonstration configurations, not
instrument or preset APIs. No dynamic routing, MIDI wheel,
LFO sync or tempo, or modulation smoothing in this increment.

#### 5.9.9 Advanced monophonic MIDI controls (locally validated on macOS)

Extends 5.9.5 note semantics: ordered set of eligible notes (pressed
or retained by sustain), with separate fixed pressed flags. Last
eligible note wins; pedal-up removes unpressed notes and restores
priority among pressed notes. CC123 releases physical keys respecting
pedal; CC120 clears all notes and emits a one-sample kill pulse.
CC121 restores supported controllers (bend center, wheel zero, pedal
up), leaving pressed notes intact. Bend LSB/MSB assembled to 14 bits,
center 8192; map each half to [-1,1] including endpoints and multiply
pitch by 2^(range*bend/12). Default range two semitones, setup 0..24.
Bend affects release tails; no smoothing or RPN support.

First three mono outputs retain indices 0 frequency (now bent),
1 gate, 2 velocity; append 3 CC1 [0,1], 4 bend [-1,1], 5 pedal
0/1, 6 kill 0/1. Apply events in order before emitting samples.
AdsrNode adds optional zero-default kill input 1: reset envelope
before processing gate at that sample. CC120 with no new note
silences immediately via the example VCA; a later same-sample note
attacks from zero. This does not reset oscillator/filter history
or all other graph state. Existing EnvelopeNode unchanged. Clients
must route kill to ADSR for reset semantics.

Example --mod=wheel uses LFO * CC1 before the existing vibrato
ratio transform; other presets retain fixed depth. --bend=N sets
range. No generic MIDI learn, channel merging, MPE, aftertouch,
dynamic routing, polyphony or hardware panic UI yet.

#### 5.9.10 Fixed-capacity polyphonic instruments (locally validated)

VoiceAllocator owns only musical policy, one selected MIDI 1.0 channel.
Capacity 1..128, fixed after construction. Idle slots by lowest index,
then oldest allocated releasing, then oldest allocated active slot.
Allocation age is an ordered slot array, not a wrapping counter.
Duplicate Note Ons are independent occurrences; Note Off consumes FIFO
by pitch, including a bounded per-note debt for stolen pressed notes.
At most 65535 outstanding occurrences per pitch; excess Note Ons are
ignored. MIDI 1.0 has no occurrence identity; this is a chosen policy.
CC123 clears outstanding key history respecting sustain; CC120 clears
all assignments/history immediately but retains controllers. CC121
centers bend, clears wheel and releases unpressed sustained notes.
A stale physical release after CC120/123 cannot be distinguished from
a new occurrence by MIDI 1.0. No automatic lost-message recovery.

PolyphonicVoiceNode is an ordinary DSP node, owning independent
CompiledGraphs built by a factory in prepare(). The pool owns six mono
sampled inputs (frequency Hz, gate, velocity, wheel, normalized bend,
sustain), N-channel audio output and mono completion output per voice.
Unused controls may be left unconnected; both outputs must be connected.
Additional explicitly declared parameter input buses are described in 5.9.13. Child graphs must
explicitly guarantee that after completion their output remains silent
and completion positive until reset, and support arbitrary subblocks.
Completion is meaningful only during releasing; it is synchronous and
belongs to the current assignment, not a delayed callback. ADSR adds
output 1, positive when idle including the final release sample.
A zero sustain level is not completion while gate is active.
Graph authors with downstream effects/tails must supply their own
completion criterion, rather than blindly expose ADSR completion.

A new opt-in Node::supports_realtime_reset() defaults false, queried
after prepare off the audio thread. CompiledGraph requires all nodes
to opt in; CompositeNode delegates recursively to its prepared child.
Existing reset semantics are otherwise unchanged. The audited synth
nodes opt in. Each new voice assignment resets its entire prepared
graph, including parameter defaults; shared patch values are restored as
specified in 5.9.13. No generic reset guarantee is
inferred from noexcept. No prepare or reconstruction during process.
Idle graphs do not run. CC120 resets the pool and silences immediately.
An instrument can use nested CompositeNodes when their children opt in.

Process ordered events at their exact offsets, in stream order, then
render the segment up to the next event with the parent's absolute
timeline. All same-offset events precede audio. Supply current controls
to active and releasing graphs. After each segment retire releasing
slots that report completion; no cross-graph feedback edge or extra
block delay. A completion inside a segment is observed by the next
allocation boundary, and the voice must remain silent meanwhile.
Mix slots in ascending index order with constant master_gain/capacity;
no active-count normalization or limiter. Hard stealing can click.
Later increments add the native example, profiling and shared parameter
distribution (5.9.11–5.9.14). MPE, global effects and allocation
instrumentation remain pending; full-buffer clearing inside child
CompiledGraph may be costly for dense events.

#### 5.9.11 Native polyphonic synthesis example (locally validated)

The example-local synthesis_voice.hpp shares oscillator, optional TPT
filter, ADSR, velocity, VCA and modulation wiring between monophonic
and polyphonic instruments. Monophonic control retains last-note legato
and its ADSR kill pulse. Polyphonic control uses the fixed voice boundary
and whole-graph reset; each voice has independent oscillator, filter,
ADSR and LFO state. The ADSR is the completion source because the VCA
follows the filter and silences its tail. LFO phase resets on assignment,
not synchronized globally across voices. Gain is applied once at the
pool output, with master_gain/capacity scaling.

The existing grafite_coremidi_synth executable retains its original
default and options. --voices=N selects the polyphonic path (1..128;
even one pooled voice has different note/retrigger semantics from
legacy monophonic legato). Same CoreMIDI and CoreAudio adapters,
processing clock, queue, sample rate, block maximum and shutdown
sequence. After audio stop the example reports idle/active/releasing
slot counts; allocation counters and optional timing were subsequently
added in 5.9.12. No backend changes in this increment.

#### 5.9.12 Opt-in processing profiling (locally validated)

ProcessingProfiler records bounded elapsed-time samples plus whole-run
totals and maxima, per-call nominal frame budgets, and over-budget counts.
ProfiledAudioProcessor decorates any AudioProcessor, independent of engine,
graph and backend. The audio path writes preallocated memory; summary()
sorts copies only after stop. Quantiles use nearest rank over the retained
prefix (capacity default 65536), not a rolling sample or whole-run estimate
if truncated. Mean load is total elapsed divided by total nominal budget.
Wall time includes scheduler preemption and timing overhead; nominal budget
exceedances are not measured hardware deadline misses or XRUNs. No platform
real-time clock guarantee. Native opt-in wraps adapter and meter; offline
benchmark wraps adapter only, excluding external event preparation.
VoiceAllocator counts accepted allocations, cap rejections, valid Note Offs,
stale/unmatched Note Offs, steals and peaks of active/occupied slots. Counters
reset with allocator reset, not CC120/123; final state inspected after stop.
No note allocation policy change.

#### 5.9.13 Shared polyphonic instrument parameters (locally validated)

PolyphonicVoiceNode exposes a separate parameter event input (index 1,
MIDI remains index 0). ParameterBank owns the authoritative patch,
including master_gain (ID 1). VoiceParameterBus declares child event
inputs and VoiceParameterRoute maps instrument IDs to receiver-local IDs.
Schema is explicit before prepare; all direct receivers must have the
target ID, compatible unit/range and identical default. Each bus has
unique local IDs and sufficient event capacity for complete replay.
A bus may fan out to compatible receivers. No graph lookup on the
processing path; prepared event buffer views are cached.

Merge boundaries of both ordered streams, MIDI first then parameter
updates at equal offsets, before rendering the corresponding sample.
The last valid parameter update wins. Unknown/invalid/out-of-range
values do not change the bank. Dirty slots receive the current snapshot
as zero-offset child events once before their next nonempty segment.
Active and releasing slots update immediately; idle slots remain dormant.
Assignment reset (including steal) marks the slot dirty; CC120 clears
sound/history but preserves patch; CC121/123 likewise do not reset patch.
Explicit node/Engine reset or successful reprepare restores defaults.
The same replay strategy applies even to a nested composite receiver
that correctly implements its published parameter interface.
No concurrent reads of live parameter values. No smoothing, automation
interpolation, arbitrary topology change or generic parameter snapshots
across threads. Receiver parameters must be idempotent scalar settings,
not action triggers, because complete bus snapshots may be replayed.

Example stable public IDs: master gain 1, filter cutoff/Q 10/11,
vibrato/tremolo/wah rates 20/21/22 (only present for enabled components).
ADSR and modulation depth controls extend this schema in 5.9.14.
Waveform, filter mode and topology remain setup-only.
The optional external control bus on connect_polyphonic_voice is
explicitly exposed via Graph::expose_parameter and can use EventIngress.
No MIDI CC mapping or live GUI in this increment.

#### 5.9.14 Dynamic envelope and modulation depth (locally validated)

AdsrNode exposes event parameters attack/decay/release in seconds and
sustain as a unitless level. Stage durations and decay target latch at
stage entry; an update does not restart or retime a ramp already running.
The current sustain setting applies immediately in sustain, or when
entering sustain after decay. This may introduce a level step. Equal
offset updates precede kill/gate handling and sample rendering. Kill
resets only envelope state; node reset resets the parameter bank too.
EnvelopeNode retains its static configuration and original behavior.
Time descriptors normally span 0..60 s, extended if an existing
constructor default exceeds 60 s; prepare validates representability
over the declared range. No smoothing.

ModulationDepthNode is an independent scalar-controlled mono transform:
bipolar d*x, ratio 1+d*x, attenuation 1-d+d*x, for clamped bipolar x.
Depth zero gives zero modulation (unity for ratio/attenuation).
Vibrato depth 0..1 ratio (default .02), tremolo depth 0..0.5 ratio
(default .4, output range .2..1), wah depth 0..20000 Hz
(default .8*initial cutoff). Wah depth is absolute Hz and does not
implicitly track later changes of cutoff. Existing example modulation
topology is retained; the affine transforms are replaced by this node.
LFO phase and filter state are not reset by parameter events.

Instrument IDs 30/31/32/33 map to ADSR attack/decay/sustain/release;
40/41/42 map to vibrato/tremolo/wah depth where enabled. Full example
schema now exposes 13 controls including master, cutoff/Q and LFO rates.
Shared patch replay is idempotent and does not retrigger envelopes.
No new backend, GUI or MIDI CC mapping. Waveform and filter mode are
still setup-only. See STATUS.md for checkpoint and validation scope.

#### 5.9.15 Native ALSA Sequencer input (initial implementation)

Linux-only component in grafite_alsa. Enumerate readable subscribable
ports excluding system and own client. One explicit client/port source
per instance, one worker owns nonblocking reads and submits to the
borrowed TimedMidiInput. Decode complete MIDI 1.0 short events; unsupported
SysEx, compound controller and non-MIDI events are counted, not expanded.
Every supported event uses monotonic receipt time; ALSA queue timestamps
have no assumed mapping to the processing clock. The ordered arrival
submission path floors mapped frames at the last accepted frame if a
new clock observation would otherwise reverse event order. Equal-frame
events retain producer order; count forward adjustments and their max
size. Strict timestamp submission is unchanged; CoreMIDI's later C2 policy
is specified in section 6.17. This is not hardware
MIDI timestamp fidelity or physical sample accuracy. Count queue overrun,
invalid, foreign, unsupported and submit outcomes. Stop requests worker
termination, joins, then disconnects and closes; inspect stats only
after stop. No automatic reconnect or multiple producers. Native
monitor uses a software-paced Engine; audio integration follows after
validation. ALSA PCM behavior is unchanged.

#### 5.9.16 Native Linux synthesis example (implementation pending validation)

Use the same portable mono/poly voice graph wiring as macOS and share
example-only parsing, output metering and post-stop voice reporting.
ALSA playback is finite, with a conservative startup/terminal reserve,
receipt-time MIDI mapped onto the DSP ingress clock, and producer
shutdown before natural PCM drain. Fixed nominal scheduling lead
1536 frames; the mapping refers to processing, not DAC presentation.
Check errors and timing diagnostics rather than retimestamping events.
No new DSP or PCM contracts, no native timestamp mapping or
latency guarantee. Inspect state after both workers have stopped.

#### 5.9.17 Opt-in scalar smoothing (validation pending)

ParameterBank still owns target values. ParameterSmoother is a fixed-state
linear ramp with duration in seconds (ceil(duration * sample rate) frames).
A target update advances on its event sample; the Nth sample reaches the
target exactly. Retarget from the current effective value; repeated
identical targets do not restart a ramp. Zero seconds preserves steps.
GainNode, base SVF cutoff/Q, ModulationDepthNode and the polyphonic master
gain opt in explicitly at construction. CV and pitch are not smoothed.
ADSR stage-entry semantics and LFO rate are unchanged.

Ordinary ParameterEvent payloads remain 12 bytes. make_initial adds a
13th byte (1) to request immediate initialization; ParameterBank applies
the same validation. Voice assignment replay uses initialization events
so a reset voice starts at the current patch targets, not default ramps.
Active and releasing voices receive ordinary replay and keep their ramps.
Initialization events are intended for patch restoration, not automation.
Master gain is advanced once per sample even when all voices are idle;
a preallocated per-segment gain array preserves per-voice summation.
Static VoiceMix offers capacity (default), root_capacity and unity
divisors, independent of occupied voice count. The latter policies do
not guarantee clipping headroom. There is no limiter.

Optional monophonic velocity smoothing affects legato note selection
and return to a held note; new attacks and all-sound-off snap. A release
tail retains the last velocity target. Hard stealing is unchanged.
Native examples opt in to 5 ms, with --smooth-ms=0 for comparison;
--mix=capacity|sqrt|unity requires --voices. All processing is bounded
and allocation-free in the changed paths by design, not instrumentation.
See STATUS.md for validation.

#### 5.9.18 Bounded voice stealing transition (locally validated)

VoiceAllocator policy, note debt, sustain, and event ordering are unchanged.
The optional transition is configured in seconds at construction; zero
preserves the original immediate reassignment. Positive durations use
max(2, ceil(seconds * sample rate)) frames, with a 100 ms configuration
limit. Allocate two channel-sized sample arrays per slot during prepare.
No extra voice graphs, delayed events, allocations or locks in processing.

At reassignment, retain the last actually mixed pre-master voice sample
per channel and reset the child immediately. For N transition samples,
blend anchor and incoming voice using w = (N - 1 - k)/(N - 1),
k = 0..N-1. The first sample equals the anchor and the last equals the
incoming sample. The child processes from the original event offset.
The same master gain trajectory and static mix divisor scale both terms.
With no prior rendered history, no transition is started. Multiple steals
at one offset coalesce; stealing during a blend uses its most recent
mixed sample. A short residual drains toward zero if the child completes
release before the blend ends, without retaining its allocator assignment.
An idle slot reused during that residual restarts from the last sample.
CC120 and explicit reset clear all transition state immediately.
Reset clears the transition counter; CC120 does not.

This is a held-sample bridge, not an actual outgoing waveform crossfade.
It removes the per-slot sample-value discontinuity at reassignment when
master gain is continuous, not necessarily slope discontinuities or all
audible artifacts. It may add a short low-frequency component. Ordinary
attacks, ADSR, pitch, and parameter smoothing are unchanged. The new
child is initially masked by the blend, not delayed in processing.
Native examples opt in to 3 ms (--steal-ms=0 for hard stealing).
Pending residuals are included in post-stop voice acceptance.

#### 5.9.19 Waveform-preserving overlap reserve (locally validated)

VoiceOverlapSpec configures zero to 32 auxiliary graphs and a bounded
overlap duration in (0,100] ms (default 10 ms). The default reserve is
zero, preserving the previous behavior. A positive reserve requires a
positive sample-blend fallback duration. Logical capacity remains the
VoiceAllocator capacity; prepare builds capacity + reserve graphs.
The nominal mix divisor is unchanged. No extra MIDI assignments or
stolen-note debt are created by auxiliary tails.

On a rendered-slot reassignment, a free reserve graph is exchanged
with the outgoing graph by unique_ptr swap. No allocation, state copy
or graph compilation occurs on the processing path. The incoming child
resets and starts at the original MIDI offset using the current patch.
The outgoing child continues at the last rendered frequency, gate,
velocity, wheel, bend and sustain controls; its last applied patch
and any running internal smoothing are retained. The auxiliary fade is
external to the child ADSR: freeze the last gate (including release if
already releasing), and apply a bounded linear fade to zero. This
avoids an abrupt gate-induced discontinuity with a zero-release patch.
New live parameter/MIDI changes do not reach the detached graph; both
incoming and outgoing signals use the same current smoothed master gain.

For N = max(2, ceil(duration * sample rate)), use complementary weights
1-k/(N-1) and k/(N-1) over k=0..N-1. The new child renders immediately
but its contribution starts at zero. The old child advances its waveform
normally instead of holding a sample. If a fading-in graph is stolen,
its last applied attack weight scales its auxiliary tail. If no graph
is free, the existing last-sample blend takes over. A slot with an
ongoing last-sample blend or an idle residual likewise uses that blend
rather than inventing a waveform history. Same-offset reassignments
coalesce. Reserve slots become free at their fixed fade endpoint;
ordinary allocator release completion does not terminate an unrelated
auxiliary tail. The mixer renders at most nominal + reserve graphs,
and tails render no more samples than their remaining duration.

CC120 and reset clear every tail; CC120 preserves patch and counters,
reset restores defaults and clears counters. CC123 and sustain retain
their ordinary logical semantics. Diagnostics distinguish sample
blends, overlaps, overlap fallbacks, current/peak auxiliary tails and
pending transition state (counting logical transitions plus tails).
The sum of nominal and auxiliary amplitudes is not guaranteed below
unity; overlapping/repeated transitions may increase headroom needs.
No clipping or limiting is introduced. This is a true waveform
overlap, not the patch's unrestricted natural release.

#### 5.9.20 Real-time state publication (locally validated)

LatestSnapshot<T> is a reusable single-producer/single-consumer
latest-value triple buffer. Three independently owned payloads are
allocated/copied at construction, outside processing. The producer
writes only its private back buffer and publishes through one
acquire-release exchange of a lock-free 32-bit atomic index/dirty
word. The consumer owns a front buffer and exchanges it with the
middle only when dirty. The front is stable until the next read,
even when the producer publishes repeatedly. Intermediate states
may be skipped deliberately; this is neither an event queue nor a
transport for sample-accurate control messages. No lock, retry loop,
allocation, or consumer-dependent wait on the publication path.

Exactly one owner on each side. Do not retain producer references
after publish or consumer references after the next read; copy
on the reader side if needed. Payloads must not share mutable
storage. Stop both owners before destruction or ownership migration.
The atomic lock-free requirement is enforced at compile time.

PolyphonicVoiceNode::enable_state_publication() is opt-in before
prepare. It allocates all three fixed-shape PolyphonicState payloads
once, with immutable parameter IDs and vector lengths. The audio
owner fills the back buffer and publishes after each nonempty
process call; reset publishes a marked initial state. Frame end is
exclusive; reset frame_end is zero, not a global clock reading.
Sequence increases across reset and stopped reprepare; physical
graph IDs are local to a prepare epoch. The mailbox address is
stable across stopped reprepare. A single consumer calls read_state()
(null if disabled), never directly reads mutable processing state.

The snapshot includes authoritative parameter targets, effective
master gain (not the per-voice smoothed child values), logical
assignments with physical graph ID and residual/attack length,
auxiliary graph IDs, remaining frames and frozen note, velocity
and frequency, sustain, wheel, bend, allocator counters, stolen
debt, overlap/fallback/sample-blend and tail counts. Detached
tails are not logical assignments. Descriptors remain immutable
metadata, separate from snapshots. No claim of a unique effective
cutoff/Q per instrument: individual voices may differ. The
publisher is one-way; incoming control remains scheduled events.
Publication is disabled by default; enabled work is bounded by
parameter count, nominal/reserve capacity and debt-table size.
Native polyphonic examples opt in with --state, read on the
application thread at about 10 Hz; no logging on audio thread.

This increment does not publish generic per-node effective values
or monophonic state, does not support multiple direct consumers,
and does not implement a GUI or MIDI CC parameter mapping.

#### 5.9.21 MIDI CC mapping and application parameter input (locally validated)

MidiCcMap is a setup-only lookup table of 128 optional absolute
7-bit CC bindings. A binding declares a stable parameter ID, range
in native units and linear or logarithmic interpolation. Validate
against the immutable descriptor schema; reject missing targets,
duplicate CCs, non-finite/out-of-range endpoints, reversed ranges
and nonpositive logarithmic endpoints. The endpoints are exact
at CC 0 and 127 (controller value, not controller number).
Reserve CC1/64 and channel-mode CC120..127, plus bank select,
Data Entry and RPN/NRPN selectors/increments; their semantics
are not replaced by mapping. No automatic mapping is installed
in generic instruments.

PolyphonicVoiceNode::bind_midi_cc() configures the map before prepare.
Matching channel CC messages are translated to ordinary ParameterEvents
at the same offset and applied through the existing parameter path.
At equal offsets MIDI is consumed first, then external parameter
events; the last valid target wins. CC121 retains the patch while
resetting the existing MIDI controls. CC120 retains targets/counters;
explicit reset restores defaults and resets the mapped-CC count.
Mapping affects live and releasing logical voices; detached overlap
tails retain their frozen child patch. Shared master gain remains live.
Mapping a knob logarithmically is independent of temporal smoothing.

io::ParameterInput is the application-side producer for a dedicated
ScheduledEventQueue bound to an external graph parameter input.
It owns a descriptor copy, validates native-unit values, and submits
ordinary ParameterEvents using either absolute DSP frame or monotonic
timestamp mapped via ProcessingClock and explicit lead. Strict time
submission rejects decreasing mapped frames; submit_arrival explicitly
preserves arrival order and returns any forward adjustment. Queue
full, clock unavailable, out-of-range time/value, unknown ID and
out-of-order are distinct results. Accepted means queued, not
necessarily delivered/applied; use queue diagnostics while stopped
and published state for actual targets. Late/drop policy is unchanged.
Each input has exactly one producer, MIDI and application use separate
queues; no MPSC queue or concurrent mutable DSP inspection is added.

Both native polyphonic examples offer --cc-map (example-local preset,
absent modules skipped, master gain capped at initial CLI gain) and
--control-demo (application-thread changes to gain and optional cutoff
at roughly 1 Hz), independently or together. Both enable state display;
the demo uses the dedicated external parameter queue and reports
acceptance, delivery, lateness, drops and arrival adjustments. It is
a demonstration, not a GUI, interactive MIDI learn or automation
recording system. Monophonic mapping/publication, high-resolution and
relative CC, runtime rebinding and multiple application producers
remain future work.

## 6. Platform and application architecture

The portable core is sufficiently established to begin the Runtime Host
and daemon incrementally; it need not implement every DSP or streaming
feature before the first daemon prototype. The library must support
embedded operation without a daemon. The eventual service hosts and
orchestrates application graphs/flows, manages lifecycle and routing, and
exposes control over IPC. Applications may be independently developed and
combine their DSP modules into a shared execution environment.

Decision (2026-12-06): libgrafite is the reusable C++ library; Engine
is a single-graph executor, and ExecutionDomain coordinates compiled
graphs. Runtime Host is reusable control-side resource/lifecycle code,
not an independent server or second DSP engine. grafited is an optional
standalone executable embedding the Runtime Host and adding a protocol,
client/session orchestration and service lifecycle. A standalone C++
application can embed the same host directly. Avoid a synth-specific
local server that duplicates grafited. The first daemon can host a
predefined synth graph before generic graph loading is implemented.

```text
Applications / CLI / GUI / Python
                |
         common control model
          /                 \
 embedded adapter        remote adapter
          |                 |
          |              grafited
          |                 |
          +------- Runtime Host
                        |
                    libgrafite
```

The embedded and remote interfaces should share control concepts, not
necessarily binary signatures or transport. IPC is for the control plane;
normal audio/event processing remains in the real-time data plane.
No direct frontend access to mutable node memory. Future analyzers may
receive deliberately published snapshots or bounded streams with defined
ownership and synchronization. Python bindings support composition,
configuration, control and offline processing; Python is not part of
the sample-level real-time path.

Third-party DSP modules should expose reusable node types; the daemon may
load and register such modules in the future. Plugin ABI, discovery,
serialization, sandboxing and binary compatibility are not specified yet.
Hierarchy (composite nodes/subgraphs) complements multi-graph scheduling;
the former concerns composition and encapsulation, the latter execution
and routing between logical graphs.

### 6.1 Repository and package evolution

The project is hosted by the GRAFITE Audio GitHub organization
(`grafite-audio`). GRAFITE remains the project name, `grafite` the
core repository and C++ namespace, and libgrafite the library name.

Keep a unified development repository while public interfaces and
cross-component contracts are changing rapidly. Repository boundaries
must follow architectural and distribution boundaries, not precede
them. The library must remain independently usable without the daemon,
GUI, Python bindings, or application-specific dependencies.

The intended distribution retains core types, runtime, general-purpose
DSP nodes, audio/event I/O and optional native backends in the core
repository. Use optional build targets rather than one repository per
backend. Before extracting dependent packages, establish installable
headers/library targets, exported CMake package configuration, tested
external consumption, and a documented compatibility/versioning policy.
Do not promise a stable ABI before the relevant contracts mature.

The daemon (`grafited`), CLI, standalone instruments and effects,
graph editors, language bindings and specialist DSP modules may
eventually have independent repositories under the same organization.
Names and extraction order beyond the core are provisional.
Dependencies should point toward the library or an appropriate shared
control contract; the library must not depend on these consumers.
Share semantic graph/control contracts where useful; embedded and
daemon-client APIs are distinct and neither requires the other.
Keep repository releases and package versions independent where useful,
with explicit compatible dependency versions and integration tests.
A multi-repository workspace or optional superbuild can support
coordinated development without requiring Git submodules.

No source split, build-target renaming or new application repository
is required for the current milestone.

### 6.2 Runtime Host and session lifecycle (5.10.1)

The first portable implementation lives in
include/grafite/runtime/runtime_host.hpp. The RuntimeHost owns one
prepared ExecutionDomain, its ProcessingClock, EventIngress and
DomainAudioProcessor. It receives a compiled domain and ordered
qualified bus addresses; neither the number of member graphs nor
the number/width of its external audio buses is fixed to a synth
or to stereo. The existing domain contract (fixed membership,
shared sample rate/block limit, compiled same-block routing) applies.
Use one serial processing owner; the host creates no DSP threads,
does not introduce an additional FIFO or duplicate graph execution.
All lookups and allocations for bindings occur off-thread.

RuntimeSession<Driver> is a scoped, noncopyable one-shot owner of
a prepared driver. The host and any processor decorators must
outlive the session; producer adapters/native MIDI input objects
must be stopped and destroyed before releasing the corresponding
queues/clock. The driver is supplied explicitly by the control owner,
which may choose a platform-specific or offline driver. It must
provide start(), stop() and synchronous quiescence through its
nonthrowing destructor; optional wait() handles finite playback.
No new uniform hardware API is imposed. The first examples preserve
the CoreAudio stop and ALSA natural wait paths respectively.
Hardware enumeration and device negotiation remain backend-specific.

Session states: prepared, running, stopped, failed. A host admits
one running session; first start seals setup bindings. Failed
start/stop/wait destroys the driver before releasing the host's
running state. The driver's quiescence contract is essential;
the wrapper cannot repair a faulty backend. Successful stop/wait
retains the driver for stopped diagnostics. Destroy it before
opening new hardware resources. Running is a control-owner
lifecycle flag, not proof of hardware health. A second run requires
explicit host reset and a fresh session/driver. All producer and
consumer owners must be quiescent before reset (DSP, ingress queues
and clock reset together) or teardown. No thread-safe lifecycle
commands, live graph replacement, hot-plug recovery or automatic
restart in this increment.

Control input queues remain independent SPSC bindings per qualified
event port, stable over stopped reset. Application/MIDI adapters
and node snapshots retain their existing semantics. Do not read
mutable domain state during processing; diagnostic audio/event
views are resolved at setup and used by the serial processing owner
or while stopped. Event views are read-only by contract; ingress is
their exclusive writer. Immutable spec and graph count can be read
independently; current processing time comes from the published
clock, not a live domain query. Frontends will consume published
state, not raw diagnostic views. Future multi-client control must
serialize commands to the relevant single producer and distribute
copies of snapshots from one consumer outside the audio thread.

Both native synth examples now share this ownership and lifecycle
foundation; their instrument construction, physical device settings,
MIDI producer, profiling and CLI remain example-local. No network,
GUI, graph serialization or mandatory backend dependency is added.
This is the initial host layer, not a complete service or universal
device manager.

### 6.3 Heterogeneous stream and transport direction

The host and eventual grafited should remain general-purpose for
continuous signals and discrete events, rather than a synthesizer
server. A graph should not distinguish whether an audio block comes
from hardware, a file, an internal generator or a remote stream.
Sources/sinks and their adapters own the I/O, format conversion,
channel mapping, timing and buffering outside the DSP nodes.

Future supported combinations include multichannel audio capture
and playback (possibly multiple devices), simultaneous file playback
and recording, internally generated or processed streams, memory
streams, analysis taps and eventually network streams. MIDI and
control events remain separate from audio but share DSP timing.
Use typed qualified graph/bus addresses and a domain scheduler;
a shared device may be arbitrated by the host rather than opened
independently by every graph. Multiple hardware clocks require
explicit clock-domain bridges, latency accounting and resampling.
The current domain uses a common rate and max block size, and
graph-level routing is fixed at preparation.

AudioBuffer is a planar block; AudioRingBuffer is an existing
fixed-capacity multichannel SPSC FIFO (complete frames, no unread
overwrite). It has been exercised in native loopbacks with optional
FIFO drift compensation and multichannel linear SRC. Retain the
FIFO as a building block at asynchronous stream boundaries, not a
mandatory buffer at every synchronous graph edge. Prefer independent
per-stream buffers sized for the source/sink's jitter, throughput
and latency requirements; buffer capacity is not measured latency.
An SPSC buffer has one producer and one consumer; fan-out needs
separate FIFOs or an explicitly designed sharing mechanism.
Define underflow/overflow, silence/drop/discontinuity, end-of-stream,
drain and shutdown policy explicitly for each stream. Publish
occupancy and error diagnostics through bounded nonblocking state.

WavReader/WavWriter and the offline FileAudioBackend already exist
for PCM16 RIFF/WAVE; reader/writer must not run on the audio thread.
Future real-time file playback requires read-ahead workers feeding
bounded FIFOs; recording requires a worker draining a separate FIFO
and finalizing the file off-thread. The host coordinates prefill,
EOF, finite playback and flush/finalization, reporting disk errors
and recording gaps rather than blocking DSP or hiding lost samples.
Large files must be streamable without full-file memory residency.
File sample-rate conversion, format extensions (e.g. float PCM,
RF64/FLAC), seek and discontinuity handling are future work. Offline
rendering need not use the same asynchronous buffering; it can
run at computational speed with synchronous file I/O outside
the real-time contract.

A transport FIFO is not a history buffer. A history buffer retains a
bounded time window for meters, scopes, spectrograms, delay, looping
or retrospective recording. Its overwrite/read ownership policy is
distinct from the FIFO; multi-reader history/analysis publication
requires explicit safe semantics. Internal synchronous delay lines
may be DSP nodes rather than inter-thread FIFOs.

Keep three distinct notions of time: hardware/device clock
(independent oscillator, possible drift), DSP processing timeline
(monotonic absolute frame within a run), and application transport
(position in media/project, play/pause/seek/loop, later musical
tempo). A paused or seeking transport must not stop the hardware
clock or rewind the DSP processing frame counter. Current clock
mapping describes processing time, not measured DAC presentation
time. Future transport and latency compensation must define how
source positions, scheduled events and device timestamps map to
the processing timeline.

These directions enable future digital mixers, pedalboards,
multitrack playback/recording, loopers, analysis and embedded
processing. A DAW is a possible client/application built on the
library/host, not a responsibility of the core. Clip editing,
project persistence, nondestructive media references, musical
transport, overdubbing, tempo, automation and plugin hosting
are additional application/infrastructure work. Generalized
multichannel hardware, asynchronous file streams, dynamic routing,
independent-clock validation, history buffers and DAW functionality
are design goals, not features of 5.10.1. They must not delay the
first host/daemon/frontend slice.

### 6.4 Daemon and frontend direction

Build the first grafited prototype around the same Runtime Host,
initially with a predefined instrument. Add a minimal local control
protocol, then a browser-based synth frontend as the first client
(the browser controls C++ DSP, not Web Audio synthesis). Native
and embedded clients remain possible. Keep network/IPC and GUI
dependencies out of the mandatory library targets. Protocol, server
library, security/authentication, client arbitration and public
resource identity are open design decisions. Default to local
access for early prototypes; do not expose an unauthenticated
remote control service. Keep unified development until packaging
boundaries and compatibility contracts justify extraction.
General graph/session loading, routing, multi-device streaming and
persistence follow the first vertical slice.

### 6.5 Initial grafited executable (historical 5.10.2 design)

Sections describing the original instrument-oriented daemon precede
the standalone extraction in 6.27; the latter takes precedence.

apps/grafited is the first actual daemon-side application, built by
the optional GRAFITE_BUILD_DAEMON target (default ON). It links the
portable host and available optional native backends, not vice versa.
The initial instrument reuses the example-local synthesis factory
and CC bindings; promotion of that factory to a reusable instrument
module and general graph registration remain future work.

The executable runs in the foreground until SIGINT/SIGTERM (or a
finite --seconds test interval). It owns one RuntimeHost, one
RuntimeSession and a predefined polyphonic subtractive synth with
stereo output at 48 kHz, max block 512, saw oscillator, lowpass
filter, ADSR and modulation modules. This restriction belongs to
the initial application, not the RuntimeHost. The host always
binds separate MIDI and parameter ingress queues and enables the
polyphonic snapshot publisher. Hardware MIDI is optional; the
fixed demo score and physical MIDI are mutually exclusive
producers of the MIDI queue. The demo submits four note events
and two parameter events at absolute DSP frames before starting.
It is a finite score, not a sequencer or transport implementation.

Native CoreAudio is selected by default on a compatible macOS
build, and ALSA on a Linux build with ALSA enabled. An unavailable
backend is rejected: no silent fallback to software-clock output.
The explicitly selected null backend discards output, with a paced
worker in live mode and synchronous rendering in --self-test.
It is not a hardware clock, real-time deadline or latency model.
The service requires an initial clock anchor and checks for
stalled publication; native MIDI attaches after that anchor.
State display is control-owner-only; callback data is inspected
after stopping. No network listener, persistent OS service
registration, external control protocol, daemonization or GUI yet.
The foreground process is intended to evolve into the long-lived
service, not a second application-specific server.

Shutdown stops physical event producers before the playback driver
and releases the driver before the host. This initial shutdown
cancels playback; it does not promise release-envelope drainage,
delivery of future queued events or final idle notes on an arbitrary
interrupt. Backend errors and selected MIDI failures are reported;
recovered XRUNs and late events are diagnostics, not a comprehensive
health guarantee. No runtime graph replacement or automatic recovery.

ALSA processor playback additionally accepts an explicit nullopt
frame limit. Finite frame counts remain positive, retain exact
finite delivery/drain behavior and continue to be tested. Continuous
mode has requested_frames=0 and continuous=true in stopped
diagnostics; its worker runs until cancellation or a terminal
error, uses the same fixed-size buffer and partial-write handling,
and skips finite drain. stop() joins after cancellation/drop.
The null PCM test exercises this branch; it is unpaced and not a
real-time device. grafited rejects the literal ALSA "null" PCM name
in favor of its own paced null backend.

The next increment defines a local client control protocol that
serializes commands on the service owner and fans out copied
snapshots to clients. No direct server/client access to live DSP
memory, no second MIDI producer sharing a queue, and no socket
operations on the audio thread.

### 6.6 Local HTTP control protocol v1 (5.10.3)

The daemon exposes an opt-in HTTP/1.1 subset on POSIX. --listen=PORT
binds only IPv4 loopback; 0 selects an ephemeral port. No listener by
default. Require GRAFITED_TOKEN (32..128 URL-safe ASCII characters;
generate a random token with at least 128 bits entropy).
All endpoints require Authorization: Bearer TOKEN. Host must equal
127.0.0.1:PORT; Origin, if present, must equal http://127.0.0.1:PORT.
No CORS, cookies, or credentials in URLs. This is a local development
interface, not TLS, multi-user authentication or production HTTP.
Do not expose through a proxy or port forwarding.

At 5.10.3 the control owner polled one nonblocking transaction at a time
(superseded by the C4 slot policy in section 6.19):
backlog 8, 8192-byte header, 512-byte target, 65536-byte response,
one-second absolute peer deadline. GET/POST only, empty request body,
no transfer encoding, keepalive, pipelining, percent encoding or
duplicate headers. Numeric query arguments are parsed strictly.
JSON responses use no-store and Connection: close. Under the original
single-slot policy a slow peer could delay other control clients, not DSP. No socket thread or network
dependency in libgrafite. Same-origin browser serving is future work.

Resource ID 1 identifies the predefined instrument within a run.
All routes have the /v1 prefix:
- GET /status: API version, running, backend, rate, block, channel,
  virtual MIDI availability.
- GET /instruments: instrument list, identity, kind, name, voice capacity.
- GET /instruments/1/parameters: ID, key, label, unit, range and default.
- GET /instruments/1/state: coherent latest snapshot sequence, exclusive
  frame end, reset, controller state, effective master gain, targets,
  logical voices and selected transition statistics; not an event log.
- POST /instruments/1/parameters/ID?value=NUMBER: native-unit update.
- POST /instruments/1/notes/NOTE?velocity=VELOCITY: configured-channel
  note on (1..127) or note off (0); note 0..127.
- POST /instruments/1/panic: scoped emergency all sound off
  (originally MIDI CC120; superseded by section 6.22).
- POST /shutdown: stop after response transmission or peer deadline.
  No guarantee of musical release or queue drain. GET cannot mutate.

202 means queued, not applied; observe the published target/state.
Arrival submission reports forward adjustment in frames. Errors:
400 invalid syntax, 401 credential, 403 Host/Origin, 404 unknown
endpoint/ID, 405 method, 409 ownership/order, 422 range,
429 queue full, 503 clock unavailable/out of range. No automatic retry.
The daemon owner is the single snapshot consumer and application
producer. It serializes independent JSON responses before the next
snapshot read. Physical MIDI and parameter commands can coexist;
virtual MIDI is rejected while physical MIDI or demo owns its queue.
Demo also owns parameter ingress and rejects parameter writes.
Virtual notes are shared-source, without per-client leases or
disconnect cleanup. Clients must release notes or explicitly panic.
Client arbitration, mixed MIDI ingress, subscriptions, graph loading
and stable resource identity are future work.

### 6.7 Communication policy and first browser frontend (5.10.4)

Decision (2026-12-06): minimize external dependencies; retain the
small in-tree HTTP adapter, rather than introduce a general HTTP
library. Use native OS socket primitives and introduce a narrow
portable socket abstraction if/when another platform is supported.
The present HTTP adapter already uses TCP over IPv4. HTTP is not the
intrinsic GRAFITE control model: future native TCP (framed/versioned
messages), Unix-domain sockets or WebSocket adapters may reuse the
same control semantics. Do not duplicate lifecycle or DSP logic.
A transport-neutral command/resource layer should emerge as a
second transport is needed; no speculative protocol implementation.
WebSocket is not implemented or required for this frontend. Avoid
external packages unless their value and necessity justify them.
Keep transport/control work separate from DSP and bulk signal I/O.

The initial UI (moved to apps/synth/web in 5.10.6e1; see 6.27)
lives in that directory (index.html, synth.css,
synth.js), with no runtime JS framework, Web Audio synthesis, CDN,
or extra service. CMake embeds the three assets in a generated
header using raw literals and tracks their configure dependencies.
The exact GET routes /, /synth.css and /synth.js serve only these
immutable assets (favicon returns 404); no filesystem traversal or
generic static directory. They are public on the existing loopback
listener and contain no token or instrument state. Host/Origin checks
remain mandatory for the assets. All API requests still require the
bearer credential. The browser asks for the token and keeps it only
in JS memory, not local/session storage, cookie, URL or embedded
HTML. CSP restricts scripts, styles and connections to the same
origin, blocks framing and form navigation; no-referrer and no-store.
No listener or UI without --listen; no external access.

The frontend uses the existing v1 schema and snapshots. Status adds
parameter_control to describe demo ownership. UI groups the exposed
parameters, uses native-unit sliders (logarithmic cutoff/Q, fourth-power
ADSR duration scaling for short times, otherwise linear), shows authoritative target and effective master gain, voice
allocation, tail count, MIDI controller state and processing position.
This is a fixed-topology subtractive-synth controller, not a graph
editor. A three-octave C3-C6 virtual keyboard and two physical QWERTY
rows (C4-B4, C5-C6) use note on/off routes. White keys divide the
available keyboard width equally; absolute black keys occupy 60%
of a white-key width and height, centered on the seams. A horizontal
scroll container preserves minimum key widths. Monitor-only keys
remain opaque, and active/releasing state remains visible. Computer
shortcuts are hidden on disabled keys. Physical MIDI and demo
disable virtual note writes but still show published note state.
Demo also disables parameter writes. No change to DSP, backend or
event queue contracts.

A single browser request is outstanding at a time. Note transitions
are ordered; local pointer/computer sources for the same pitch are
deduplicated. A bounded 128-entry pending note queue prioritizes
notes and panic over coalesced latest-value parameter updates
and periodic snapshot reads (target about 10 Hz when idle).
Overflow explicitly schedules panic; no blind retry of a POST.
A 202 response is queued, not applied. Slider displays track pending
targets until snapshot acknowledgement or bounded reconciliation.
Pointer release/cancel, keyboard release, blur and visibility loss
release local notes on a best-effort basis. A failed/ambiguous
command locks further writes until explicit panic or reconnection;
connection failure requires reconnection and explicit panic to recover
uncertain note state (independent of the MIDI source after C6b). Abrupt navigation, tab crash or multiple clients
can still leave held notes or conflicting ownership; there are no
per-client leases/disconnect guarantees. All sound off affects the
selected instrument (including physical MIDI after C6b).
Browser polling and software pacing are not
measured musical latency. No audio level meter or oscilloscope yet:
master gain is a control value, not measured output RMS.

The existing Python integration test now checks the public assets,
MIME types, absence of credential, security headers, Host/Origin
and protected API behavior. Actual browser rendering and input
behavior require local manual validation. The first UI does not
imply support for arbitrary graphs, runtime device selection,
preset persistence or general-purpose native GUI toolkit.

### 6.8 Listener restart and native MIDI diagnostics (5.10.4b)

The local listener sets SO_REUSEADDR before bind, not SO_REUSEPORT.
This permits restart while closed TCP connections are still in
TIME_WAIT, without intentionally sharing a live listener.
Bind failures identify the actual loopback address and port and
suggest stopping a conflicting listener or selecting another port.
--listen=0 selects an ephemeral port. No silent fallback.

Native MIDI startup reports the selected index, name and backend
endpoint/address after successful attachment. At shutdown, after
quiescence, report the existing CoreMIDI callback/packet/message,
timestamp, parser and rejection counters, or corresponding ALSA
receive/decoder/ordering/rejection/overrun counters. Report no input
activity as an informational warning, not a failure: an idle
physical keyboard is valid. An active callback with no accepted
messages is distinguished from absence of callbacks. Queue/clock
submission errors, CoreMIDI busy callbacks and ALSA overruns/invalid
messages contribute to unsuccessful health; parser discard counters
are diagnostic (unsupported formats may be intentional).
Healthy is not proof of peripheral connectivity or audible playback.
No new cross-thread reads, automatic reconnect or backend changes.

The HTTP integration test attempts a concurrent bind (must fail)
and immediately starts the second session on the first session's
port after HTTP shutdown. Tests use an initially OS-assigned port
and keep the same existing auth/asset/DSP regression.

### 6.9 Fixed multigraph instrument hosting (5.10.5a)

The first extension from one to multiple instruments is a fixed
startup registry, not a general graph loader. --instruments=1..4
(default 1) creates independent instances of the existing subtractive
synth factory, with the same per-instance voice/reserve/channel/gain
configuration. N>1 requires --listen and excludes --demo. No changes
to the portable RuntimeHost or ExecutionDomain contract.

InstrumentRuntime owns its schema, MIDI and parameter adapters and
qualified port identities; the shared SynthRuntime owns the host
and fixed registry. Compiled graph storage belongs to RuntimeHost;
all adapters are bound at setup and destroyed before host. IDs
1..N identify the instruments and their domain graphs within this
run, not persistent identifiers. N>1 adds graph N+1, an explicit
stereo summing destination (domain fan-in) followed by a fixed
GainNode at 1/N. The native backend receives only this stereo output.
N=1 bypasses the mixer to preserve previous processing and amplitude.
Normalization is a static headroom policy, not a limiter or automatic
gain compensation. All graphs use the same DSP timeline (48 kHz,
maximum block 512); execution is serial and topology fixed.

Per-instrument MIDI and parameter inputs have independent queues,
schemas and state snapshots. Native MIDI, if selected, belongs
exclusively to instrument 1; other instruments can receive HTTP
virtual notes. No duplication of native events or shared producer
queue. Demo remains single-instrument. Parameter changes and panic
are scoped by instrument ID. Same numeric parameter ID in different
resources does not imply shared state.

The v1 resource URLs /v1/instruments/ID/{parameters,state,notes,panic}
now resolve ID against the registry (404 for invalid/unknown IDs).
GET /v1/instruments lists all instruments, their graph ID, voice
capacity, channel and virtual_midi/parameter_control capabilities.
GET /v1/status adds instrument_count and graph_count; legacy global
channel/virtual_midi/parameter_control fields describe instrument 1.
No mixer API yet. Each snapshot is coherent per instrument; successive
requests to different resources are not an atomic global snapshot.
Stopped diagnostics aggregate all queues; --state prints each
instrument separately in multi mode. Browser controller still targets
instrument 1 and indicates its index if more than one exists.
Other instruments are accessible through the existing HTTP API.
Frontend selection will follow this hosting validation.

The deterministic --self-test-multigraph checks two independent
instruments, overlapping notes and independent parameter targets,
samples of the actual stereo output versus averaged diagnostic
views, graph count, delivery and final idle. HTTP integration tests
registry/unknown IDs, state isolation, independent targets and scoped
panic, same-port restart and exclusive bind. No claim of arbitrary
graph/module registration, runtime graph mutation, multi-device clock
management, dynamic routing or preset persistence yet.

### 6.10 Multi-instrument browser control (5.10.5b)

The selector uses the fixed startup registry and per-resource capability
metadata. All queued notes, parameter commands and panic carry the
destination ID. The browser has one outstanding HTTP request, including
selection reads. A switch freezes new input, appends releases for the
distinct locally held notes (bounded by the keyboard's 37 notes), drains
the old note and parameter commands, then reads the new schema and state
before updating the selected resource. HTTP 202 is queue acceptance, not
a DSP completion barrier. Release tails may continue after switching.

A failed write cancels the transition, clears pending local input and
marks the original resource uncertain. Explicit scoped panic or reconnect
to the same resource is required for recovery; selection cannot bypass
uncertainty. A failed selection read retains the previous instrument.
No implicit panic on switching; the preexisting input backlog panic is
still scoped to the current instrument. No per-client note ownership or
session identity is added; simultaneous clients playing the same note
and service restarts remain limitations. The UI shows physical MIDI,
virtual MIDI or demo ownership using resource metadata.

The optional Node.js test exercises the actual controller with a minimal
DOM and simulated requests; HTTP integration and DSP self-tests remain
separate. No changes to the runtime, API version or native backends.

### 6.11 Setup-time module registry and factories (5.10.5c)

ModuleRegistry is a reusable, explicitly owned, setup-only component in
grafite/core/module_registry.hpp. ModuleDescriptor identifies a node
type using a string key, a label and typed constructor options with
defaults and optional string choices. ModuleValue supports signed
64-bit integers, doubles and strings. Resolve rejects unknown options,
incorrect types, nonfinite doubles and invalid choices; constructors
remain authoritative for semantic ranges and cross-option constraints.
No implicit numeric coercion. No runtime parameter updates through
ModuleConfig; initial parameter values are constructor options and
subsequent updates continue through the existing parameter event model.

ModuleFactory returns a fresh unique_ptr<Node>. The registry does not
own or prepare instances. Graph::adopt_node transfers ownership and
assigns the local structural NodeId; the typed add_node API remains
available and delegates to the same ownership path. ModuleRegistry::
describe copies actual structural ports and parameter descriptors,
scoped by event input, from a configured node. inspect constructs a
temporary unprepared instance for the same purpose. This avoids
duplicating variable channel counts and configured parameter defaults.
No stable port names or complete static option bounds are claimed;
construction and inspection may allocate and throw.

grafite/dsp/builtin_modules.hpp explicitly registers nine existing
native node types: gain, oscillator, VCA, ADSR, SVF, LFO, control math,
modulation depth and MIDI note controller. Applications may register
custom node factories without any dependency on grafited, HTTP or
device backends. Keys are provisional in-tree type identifiers, not
a versioned plugin ABI. Registry operations are not thread-safe and
must not be performed in the audio callback. No static registration,
JSON parser, dynamic loading, graph mutation or changes to processing.

Declarative graph construction will build on this contract in the next
increment; graph interfaces, external connections and structural
validation remain the responsibility of Graph and its compiler.

### 6.12 Declarative graph construction (5.10.5d)

GraphDefinition is a reusable in-memory C++ recipe with named module
instances, typed constructor options, named external audio/event ports,
and six typed connection categories (internal, boundary input and
boundary output for audio and events). Node endpoint indices are local
to the port kind/direction; boundary names share Graph's per-kind and
per-direction scope. Instance names are unique within the definition;
they are not runtime NodeIds or persistent session IDs.

GraphBuilder borrows a ModuleRegistry and creates fresh nodes for each
build. BuiltGraph contains the ordinary Graph and separate GraphBindings
maps from names to local IDs. compile() consumes the new Graph and
returns CompiledGraph with the same bindings. IDs remain usable for
that build only; topological execution order is independent of declared
node order. No runtime name lookup is required. Existing Graph methods
validate channel counts, port indices, input ownership and output
connections; the compiler detects cycles. build() alone does not
validate acyclicity. Failure returns no partial graph; custom factory
side effects are not rolled back.

ParameterExposureDefinition explicitly copies a configured descriptor
from a directly connected event input. The first implementation requires
exactly one destination for an exposed graph event input and retains the
original parameter ID. Event fan-out without exposure is supported;
translated IDs or shared parameter fan-out remain explicit Graph
operations until a clear mapping contract is established.

No JSON parser, file format, new runtime path, graph mutation, or
session configuration yet. The builder is setup-only and independent
of native audio/MIDI, grafited and HTTP. Existing programmatic graph
construction is unchanged.

### 6.13 Declarative domain and runtime construction (5.10.5e)

DomainDefinition declares named graph instances and qualified audio
routes between their named boundary ports. DomainBuilder compiles each
GraphDefinition using a common ProcessSpec and constructs the existing
ExecutionDomain. The first declared graph is the primary graph;
DomainGraphId follows declaration order, not execution order.
DomainBindings resolves names to qualified addresses during setup;
its graph-local bindings are valid for that build only. Existing domain
validation and execution-plan compilation implement channel checks,
same-block routing, deterministic fan-in/fan-out and cycle rejection.
No implicit mixing normalization, conversion or intergraph event
routing is added. A domain must contain at least one graph.

RuntimeDefinition adds ordered backend input/output bus bindings and
named SPSC ingress queues with capacities. RuntimeBuilder constructs a
stationary RuntimeHost, returning its ownership, domain bindings and
borrowed queue pointers. DomainAudioProcessor and EventIngress retain
responsibility for rejecting duplicate or routed backend input bindings
and duplicate queue destinations. Duplicate output bindings are allowed.
The host owns the queues; names are control-side aliases, not transport
identities. Queue capacity and compiled per-port event capacity remain
distinct. Empty bus and queue lists are supported.

The driver and RuntimeSession are selected and managed by the caller.
All builders are setup-only and require the registry to outlive them.
No new execution path or native backend dependency. Each build creates
independent state. The offline regression uses a heterogeneous domain,
same-block fan-in/fan-out, sample-accurate independent event queues,
ordered external buses, reset and invalid definitions.

This is the generic C++ hosting layer. The subsequent 5.10.5f
integration (section 6.14) uses it for the fixed grafited startup
topology; arbitrary recipe loading still needs a resource identity
and control contract. No file format, runtime graph replacement,
intergraph event routing or plugin ABI.

### 6.14 Declarative hosting of the existing synth application (5.10.5f)

grafited now constructs its fixed startup instrument/mixer topology
through RuntimeDefinition and RuntimeBuilder. The existing native
example voice recipe is factored into make_polyphonic_voice, while
connect_polyphonic_voice preserves its previous public helper signature
and wiring. The app registers a local subtractive-synth factory with
typed options and a per-build resource key. This recipe is not a core
built-in module or a public serialization contract. CC mappings and
snapshot publication are enabled before preparation, as before.

The application-local factory records borrowed pointers keyed by the
explicit resource name. After the build the instrument adapters bind
to these exact instances, qualified output addresses and named queues.
RuntimeHost owns the nodes and queues; adapters are destroyed first.
The local registry and pointer table are discarded before processing.
There is no setup lookup or new ownership in the audio path.

GraphDefinition also supports ParameterBusExposureDefinition to
publish all descriptors of a single directly connected receiver.
Individual and whole-bus exposure share routing and duplicate checks.
The synth publishes its full existing parameter schema through this
mechanism; no duplicate hard-coded parameter list.

Single-instrument bypass, 1/N mixer normalization, graph IDs, MIDI
producer ownership, queue capacities, snapshot semantics, API v1 and
frontend are unchanged. Existing deterministic synth and multigraph
self-tests and HTTP regression exercise the new hosting path.
No arbitrary user graph loading, new HTTP resource kinds, new backend
or persistent identity is introduced here.

### 6.15 Future multicore DSP execution (agreed 2026-12-07)

Scalability across embedded single-core and multicore workstation
systems is a project objective. The present processing plan remains
serial and is the reference path. This decision does not add a
thread pool, API, scheduler or real-time guarantee today. Control,
MIDI and I/O concurrency is distinct from parallel DSP processing;
SIMD is also a separate optimization.

Preserve explicit dependency graphs and state ownership so compilation
can later produce bounded parallel schedules. Independent domain
graphs are the first candidate, then groups of independent voice
graphs, then sufficiently coarse independent graph branches. Do not
assume that every node can be safely run concurrently. Shared event
state, snapshots, voice allocation, reset and routing need explicit
ownership and dependency contracts.

Future execution policies must retain a configurable serial path.
Worker resources, task storage and routing plans are prepared outside
the callback. No thread creation, allocation, I/O, unbounded waits,
or destruction on the audio thread. Avoid nested independent pools;
coordinate a bounded runtime-owned executor and worker budget.
An OS-specific real-time scheduling and synchronization design must
be validated before claiming real-time safety. Offline execution may
use different scheduling policies without changing DSP semantics.

Preserve same-block dependencies, sample timeline, event ordering and
deterministic fan-in reduction (canonical contributor order), rather
than accumulating into shared destinations concurrently. Establish
numerical equivalence with the serial reference. Buffer reuse and
aliasing optimizations must respect concurrent lifetimes, not merely
a serial topological order. Profile under realistic load, across
block sizes (32/64/128/256/512), report tails/deadline misses/XRUNs,
and measure speedup against coordination overhead and serial baseline.
A multi-core machine alone is not evidence that a specific parallel
schedule meets its deadline. Default parallel execution is not yet
selected.

### 6.16 Consolidation constraints before session persistence

The review assessment and 5.10.C roadmap guide bounded work without
changing the fundamental Graph/CompiledGraph/ExecutionDomain/
RuntimeHost separation. Preserve setup-only factories, typed bindings,
real-time processing ownership and existing CLI/HTTP behavior. Harden
public adapter input validation and event/clock contracts explicitly.
Keep application output protection outside generic DSP algorithms.
Decouple transport from control semantics without introducing multiple
concurrent producers to a SPSC queue. Keep loopback-only HTTP until a
separate remote-control security contract is agreed.

Persistent identities will be separate from current numeric runtime
IDs. Configuration, preset values and transient DSP state are separate
concerns. Start with stopped-runtime topology replacement and do not
make live graph replacement or musical transport prerequisites.

### 6.17 Processing-time and ordered native MIDI (5.10.C2)

This contract supersedes the older per-block-only anchor and strict
native packet submission descriptions in sections 5.9.3–5.9.4.
ProcessingClock remains a nominal-rate observation in the monotonic
processing-entry timebase, not a hardware presentation clock. Direct
AudioProcessor::process calls retain per-block clock publication.
Drivers splitting one render request may call begin_render_batch(time)
once before the first nonzero block and end_render_batch() once after
the last; calls are serialized, paired and non-nested. A missing time
samples the monotonic clock only if EventIngress has a clock attached.
Decorators must forward the hooks. The default hooks do nothing for
other processors. PlanarOutputRenderer validates its buffers before
opening the batch and does not open one for zero frames. EventIngress
publishes the current DSP frame once at batch start, retains this
anchor through all subblocks, and still clears/drains each subblock
using its actual frame position. Reset is quiescent only.

CoreAudio samples processing entry in the shared steady-clock epoch
at callback entry, passing it to the renderer. The native
AudioTimeStamp host time remains used for callback-gap diagnostics:
it describes the native render/presentation timeline and is not
silently substituted for processing time. ALSA renders one software
block per process call, preserving pending PCM data across partial
writes; no new publication for those writes. Null/offline processing
retains its existing per-block semantics. No calibrated hardware
clock, latency measurement or physical timing accuracy is implied.

TimedMidiInput::submit retains strict queue ordering.
submit_arrival retains its existing receipt-time semantics. The new
explicit submit_ordered accepts a caller's coherent clock snapshot
and original timestamp, using the existing SPSC floor operation.
MidiPacketInput obtains one snapshot per packet, so same-packet
messages use the same nominal time mapping even if the publisher
advances. Native Mach timestamps remain converted as before, with
receipt fallback only for zero or unrepresentable native times.
A valid mapped frame preceding the last accepted queue frame is
advanced to that frame, never reordered or dropped solely for that
regression. This policy explicitly prioritizes serialized packet
order (including note-off) over genuinely regressive native times;
it can compress inter-event timing. Count native-time regressions
between consecutive non-fallback packet observations separately
from accepted frame adjustments and their maximum size. Invalid or
out-of-range timestamps and full queues still reject; rejections do
not advance the queue floor. No retry, sort, extra producer, or
automatic recovery from lost events is introduced.

The native callback gate still rejects overlapping callbacks rather
than blocking. Busy list/packet and closed list/packet counters are
distinct: closed counts describe lifecycle rejection and may change
if late callbacks occur after shutdown; they do not represent an
active-stream error. Read decoder statistics only after stop and
queue statistics after both threads stop. Recreate the decoder with
a new native stream. A native regression or forward correction is
diagnostic evidence, not proof of measured latency.

### 6.18 Audio boundary robustness and output protection (5.10.C3)

Public Engine/ExecutionDomain/CompiledGraph processing and input clearing
ignore oversized requests before modifying state. Zero blocks remain
no-ops. The prepared graph's internal Node/ProcessContext preconditions
remain explicit. AudioBuffer rejects size multiplication overflow;
planar views can validate metadata (capacity, null data, stride and
representable offset). This cannot establish allocation extent/lifetime
or disjoint external writable buses; callers still guarantee those.

EngineAudioProcessor and DomainAudioProcessor validate bus counts,
channels, frames and layouts before copying, clearing or draining events.
On invalid nonzero metadata, increment invalid_blocks(), do not advance
the DSP timeline or consume events, and clear the available prefix
min(requested, declared frames) of each independently valid output view.
An invalid view is not dereferenced. RingBufferEngineProcessor and
RingBufferPlaybackProcessor apply the same policy within their known
boundary contracts (the downstream processor owns its expected width).
AudioRingBuffer read/write reject invalid metadata before transfer.
Counters are inspected only while quiescent. An explicitly opened
render batch may already have published its first anchor before a
subblock rejection; processing and draining are still skipped.

CompiledGraph clears each node audio output only over frames() per
channel, preserving the unused tail. Downstream consumers must not
read past the active region. EventBuffer remains append-only; valid
timing requires nondecreasing offsets in [0, frames). Graph validates
each external event input and produced node output once per block,
discarding the entire malformed sequence and incrementing a
quiescent invalid_event_sequences counter before fan-out. Reset
clears the counter. Equal offsets preserve producer order; no sorting,
retry or event payload policy is added. Direct Node callers must obey
the same contract. This is diagnostic containment, not recovery of
missing note-offs. The bounded validation cost scales with event count.

OutputProtectionProcessor is an optional outer AudioProcessor
decorator, forwarding render batch hooks. It checks writable output
metadata, replaces NaN/Inf with zero, and hard clips finite samples
outside [-1,1] only in the processed region. Counts clipped samples,
nonfinite replacements and invalid blocks, read after stop. It is
not a lookahead limiter, dynamics processor or loudness guarantee.
grafited enables it by default (including the null backend) and
supports --output-protection=on|off. Metering remains inside the
protection boundary, so raw nonfinite samples still mark the run
unhealthy even if replaced. Offline/self-test graph values remain
unmodified; users may explicitly wrap other processors. The core
GainNode and graph mixing do not clip. No new DSP algorithm or
hardware latency guarantee is introduced.

### 6.19 Application boundaries and local transport (5.10.C4)

grafited is an application, not a mandatory dependency of the DSP core.
main.cpp is the entry point; options.hpp/.cpp owns CLI parsing;
synth_runtime.hpp owns the current prepared instrument registry and
binding/control adapters; service.hpp/.cpp owns lifecycle, backend and
MIDI sessions; control.hpp/.cpp owns v1 routes and serialized mutations;
json.hpp owns formatting/numeric parsing; http_response.hpp defines the
transport-neutral response value. local_http.hpp owns framing,
authentication and sockets; self_test.cpp owns offline test recipes.
The current instrument runtime is still subtractive-synth-specific;
future persistent resource definitions and generalized hosting are
separate milestones. No new public core API or network dependency.

Shared synthesis recipes and application-side helpers live under
apps/common/synthesis, in grafite::app::synthesis. Example headers
forward existing names to the shared implementation; example CLI and
demo loop remain example-specific. grafited no longer includes examples/
or uses its include directory. Shared headers are internal application
support, not a separately installed library or stable public API.

The C4 transport supersedes the single-slot polling policy in 6.6.
Eight fixed connection slots and backlog eight; at most four accepts
per poll, then visit each slot once from a rotating starting index.
At most one nonblocking receive (4096 bytes) and one bounded send
(8192 bytes) per slot per visit. Absolute one-second deadline begins
at acceptance, not extended by activity. Reclaim expired slots before
admission. Header limit 8192, target 512, encoded response limit 65536.
Excess peers wait in the OS backlog; there is no guarantee of progress
if all slots are occupied until a slot closes/expires. No keepalive,
pipelining or request body support. Response generation is control-side,
bounded by the existing resource limits, not a real-time operation.

All handlers run synchronously on the same service owner, so parameter
and virtual MIDI queues retain single-producer ownership and snapshot
reads retain single-consumer ownership. Requests are dispatched in
poll/service order, not a global network-arrival order; each connection
has one transaction. Host, Origin, token, static asset exemptions and
API v1 route/status/schema contracts are unchanged. Once shutdown is
accepted, stop admission, close incomplete requests without invoking
their handlers, and drain already prepared responses (including the
shutdown acknowledgement) within their existing deadlines. No further
mutations are dispatched. Signal/timeout shutdown keeps existing
immediate-stop semantics. This is bounded local control, not an
Internet-facing service or a guarantee of hard real-time latency.

### 6.20 Portable package and repository hygiene (5.10.C5)

The core remains a header-only INTERFACE target. Source builds retain
grafite_core and add the grafite::core alias; installed packages expose
the same namespaced target via export name core. C++20 and portable
include paths are usage requirements; private diagnostic flags do not
propagate. A relative GNUInstallDirs layout installs portable headers,
license and CMake configuration/export/version files. The first
package excludes native ALSA, CoreAudio and CoreMIDI headers/targets
and their legacy I/O shims, daemon, recipes, examples and development
tools. Platform source targets remain available from the repository.
Native package export/dependencies are deferred until needed.
find_package(grafite CONFIG) does not require platform SDKs.
The version file uses ExactVersion and ARCH_INDEPENDENT: this is
an experimental 0.x header-only API, not an ABI stability promise.

CMake 3.16 top-level detection preserves standalone defaults; when
embedded using add_subdirectory, tests, examples, optional backends,
daemon and install default to OFF. Options remain explicitly
overridable. The installed consumer test installs to a temporary
prefix under the build tree, relocates it, configures an independent
project using only grafite::core, and builds/runs a sample-accurate
gain regression. The source consumer repeats that processing using
add_subdirectory and checks optional defaults. No system installation,
SDK dependency or network access is required.

Development scripts live under tools/ (tools/output/ is ignored).
The Git branch remains develop. Old untracked develop/output is
still ignored; users may move those reports separately. Removed
scratch write probe, verified comment-only files, and redundant
empty placeholders. Retained actual compatibility shims, native
source files and planned Python binding directory. The working
checkpoint links to archived historical records rather than repeating
them; see the development workflow for current commands.

### 6.21 Live control transport resilience (5.10.C6a)

The optional HTTP listener retains a single service owner and eight
slots. Each poll services existing peers before bounded admission
(four attempts). An absolute 250 ms header deadline cannot be extended
by fragments; a prepared response has its own one-second deadline.
A full slot set may replace the oldest empty peer at least 50 ms old
only after successful acceptance and configuration of a replacement.
Partial requests and prepared responses are not evicted. Resource
exhaustion backs admission off for 50 ms without blocking the owner;
transient peer errors consume admission budget. Configuration errors
close only the accepted descriptor. Unexpected listener failures and
other standard exceptions in live polling disable the HTTP transport;
the driver/session remains active. An already accepted shutdown is
honored. Startup validation remains fatal. Transport degradation is
logged and reported separately from audio health at eventual shutdown,
with nonzero exit if the requested control service failed. No automatic
restart, alternate control path, hard latency bound or DSP change.

### 6.22 Emergency control and diagnostics (5.10.C6b)

Panic is independent of MIDI producer ownership and capacity. The
control owner atomically ORs resource bits into a lock-free mailbox;
a global request sets all instrument bits together. Before a valid
nonzero DSP block, the processing owner moves the observed bits into
in-flight bits using a bounded strong-CAS sequence (at most four
attempts: the only concurrent writer can only add request bits).
Repeated requests before capture coalesce; requests after capture
remain pending for a subsequent block.

For each selected resource the audio owner cancels the currently
published MIDI queue prefix in O(1), including future timestamps, then
uses the prepared node's all-sound-off operation and clears sustain.
CC120 itself retains its existing MIDI semantics. Child graph reset,
voices, stolen-note debt and overlap transitions are cleared;
parameter targets, parameter queue, wheel/bend and accumulated
statistics survive. Publications after the queue cutoff may be
rendered normally, even in the current block. Panic is not a permanent
mute and cannot undo already rendered device buffers. The producer's
timestamp watermark remains intact; an older newly mapped timestamp
can be adjusted to that watermark by the existing ordered policy.
No second producer, queue reset, allocation or I/O on the DSP path.

The app-local PanicProcessor forwards render-batch hooks and calls
the existing host adapter. It publishes coherent per-resource panic
totals and clears in-flight bits only after the processed block and
voice publication. /v1/status exposes pending scope (any instrument)
and control-owner HTTP counters; /v1/instruments/ID/state exposes
panic_pending, panic_batches and panic_discarded_midi. Counters count
completed processing batches, not HTTP requests. Each panic snapshot
is coherent internally; instrument snapshots and live transport
counters are not one globally atomic capture. A false pending flag
after a successful request observes the preceding acknowledgement.
Intentional cancellation is not a queue overflow or unhealthy exit.

POST /v1/instruments/ID/panic and POST /v1/panic are authenticated
emergency commands; 202 retains queued/adjustment_frames fields
(0 for this non-timestamped command). Virtual note commands for
pending resources return 409; physical MIDI stays connected. Browser
scoped and explicit global controls wait for acknowledgement; no
automatic retry or global panic on disconnect. The fixed four-resource
registry and existing API v1 routes are preserved. No new transport,
graph replacement or hard latency guarantee.

### 6.23 Persistent session model (5.10.6a)

The setup-only header-only namespace grafite::session separates persistent
configuration from numeric build identities and mutable DSP state.
SessionDefinition carries schema version 1, identity/label, ProcessSpec,
graphs, intergraph audio routes, ordered logical input/output bindings
and named event queues. Graphs carry modules, symbolic boundary ports,
six link categories and individual/bus parameter exposures. IDs are
case-sensitive ASCII machine keys (1–128 characters; first letter or
underscore; then letters, digits, underscore, hyphen or dot).
Labels are independent presentation strings. Graph IDs are session-scoped,
module IDs graph-scoped, port IDs scoped by kind/direction, bus IDs
by direction, queue IDs by session. Declaration order is preserved for
execution construction and driver buses; no promise of bit-identical
floating-point results for arbitrary reordered accumulation routes.

ModuleContracts is an explicit application-owned companion to the
existing ModuleRegistry. A contract assigns stable names to typed local
port indices and has an exact positive version. Nine built-in recipes
have version-1 contracts via register_builtin_contracts; applications
can supply others. Configured instances are inspected for complete port
counts by kind and unambiguous parameter keys/IDs. The provider owns
semantic compatibility (including defaults, units and port ordering);
the framework cannot infer semantic equivalence from counts. Only one
current contract per type is supported; incompatible versions reject.
Constructor values resolve through ModuleRegistry; parameter addresses
use (graph ID, external event input ID, descriptor key).

SessionBuilder::resolve converts symbolic references and configuration
into RuntimeDefinition plus setup-side logical bus indices and exposed
parameter descriptors. SessionBuilder::build additionally constructs
a fresh prepared host using RuntimeBuilder; existing graph/domain
validators remain authoritative for channel compatibility, routes and
cycles. The caller retains the original SessionDefinition and manages
driver lifecycle and candidate replacement while stopped. No numeric
IDs, buffers, active voices, native device selectors or credentials
belong to the persistent model. No JSON, I/O, resource-budget policy
for untrusted files, migrations, presets or grafited integration yet.
Factories must be deterministic in their configured interface; inspection
and construction instantiate separately. No RT execution path changes.

### 6.24 Session JSON and file I/O (5.10.6b)

Session configuration uses versioned UTF-8 JSON, separate from audio
data and native device credentials. See SESSION_FORMAT.md for the schema
and example. session_json.hpp exposes deterministic serialization
(readable by default, compact optional) and structural deserialization.
The private parser/writer has no dependency outside C++20 and is not
a public general-purpose JSON API. Object keys are sorted; declaration
arrays preserve order. Empty optional arrays/config/labels are omitted.
ModuleConfig values are untagged JSON numbers or strings. The writer
preserves the lexical real variant by emitting a decimal point or
exponent for doubles. Registry-independent decoding infers int64 or
double from spelling. Registry-aware decoding takes the expected
type from ModuleDescriptor: exact decimal-to-int64 conversion before
binary rounding, and exact int64-to-double conversion for integer
spellings. Decimal/exponent real spellings use normal finite binary64
conversion. String/numeric coercion is not supported. Registry-aware
reading validates option names and enum choices without constructing
nodes or materializing omitted defaults. SessionBuilder checks contract
versions and graph semantics; direct C++ registry/builder typing stays
strict. Finite real values use classic-locale max_digits10 output and
locale-independent parsing (from_chars or classic-locale fallback).
JSON readers in languages with binary64-only numbers need lossless
integer handling outside the safe integer range. No compatibility
reader for the unreleased experimental tagged schema is provided.

Only format grafite.session, schema version 1 is accepted. Duplicate
members, unknown fields, missing required fields, malformed UTF-8 or
surrogate pairs, invalid numeric syntax and incompatible versions reject.
Parser limits are 8 MiB document, 1 MiB decoded string, depth 48,
250000 value nodes and 128-byte number tokens. These bound JSON parsing,
not DSP allocations or custom module factories. Structural decoding
does not instantiate modules: SessionBuilder::build is a separate
semantic/graph validation step on trusted configurations. No migration
or silent field dropping; future schema changes need explicit adapters.

session_file.hpp loads bounded regular files and stages a complete
serialized file in a uniquely reserved sibling directory, then closes
and renames it over the destination. No original in-place truncation;
failures before rename leave the previous file intact. Regular targets
only (no symlinks); trusted directory and local filesystem assumed.
No fsync/power-loss durability, old metadata preservation, concurrent
writer coordination or hostile filesystem race guarantee. Filesystem
and parse errors carry path context. No runtime, backend, daemon or
processing-path change; file operations occur only on the control side.

### 6.25 Initial parameter state and graph presets (5.10.6c)

Constructor config controls topology, capacity and default values.
SessionDefinition::parameter_state is a sparse set of initial scalar
targets addressed by graph ID, external input ID and parameter key.
It is not a serialized event queue or signal history. The builder
resolves all targets, ranges, uniqueness, ingress existence and
per-queue/per-event-port capacity before host construction. Fresh
queues receive initialize events at frame zero before producers or
processing start; receivers supporting initialization set smoothing
immediately. The application must reserve that initial event budget
and not overload it with other frame-zero events. Omitted entries
use constructor defaults. Host reset clears pending events and DSP
state; rebuild the session (or explicitly reinitialize) for another
restored run.

Node::parameter_target is optional quiescent/processing-owner
introspection, not a thread-safe live read. ParameterBank-based gain,
ADSR, LFO, modulation depth, SVF and PolyphonicVoiceNode expose the
authoritative applied target, not the instantaneous smoothed value.
RuntimeHost::stopped_parameter_target rejects running access and
resolves build-local graph/node IDs. capture_applied_state reads all
queue-bound exposed parameters (optionally one graph) only when
processing and producers are quiescent. Unsupported target access
fails; no defaults guessed. Pending events are not captured. Before
first processing even the initial queued values are not applied.

A preset is a sparse graph-local list of input/key/value and semantic
receiver (module identity, type, contract version, input port, unit).
Capture from quiescent applied state or explicitly supplied coherent
caller values. Caller owns provenance for supplied requested or
published live targets. A preset can be recalled on a different graph
or session with compatible symbolic receiver contracts and valid
ranges. with_preset returns a privately validated definition overlay,
without changing the original or active runtime. No generic atomic
live recall, generic live snapshot publication, event rescheduling,
voice history or topology replacement is implied. Preset JSON uses
format grafite.preset and its own schema version 1; shares bounded
parser and staged file I/O with sessions.

5.10.6d will move towards generic hosting and symbolic client control;
5.10.6e extracts the prototype synth-specific runtime/recipe/frontend
into an independent application. The daemon should not require
application-specific code for clients using registered modules. Keep
standalone library usage and defer dynamic plugin ABI/repository split.

### 6.26 Generic daemon session hosting (5.10.6d)

In 6d grafited --session selected a separate application-independent
runtime path. Since 6e1 this is the only daemon path, and the previous
synth CLI, UI and resource routes belong to grafite_synth.
SessionRuntime explicitly registers built-in
modules/contracts, resolves a trusted local file, constructs the host
and prebinds producer adapters. No graph-specific factories or
synthesis includes in this path. SessionNullDriver supplies preallocated
zero input buses and discards outputs; native output adapters require
no input and one stereo output bus. Operating limits are application
policy, not library schema limits. See GRAFITED_SESSION.md.

The same opt-in authenticated loopback HTTP v1 transport exposes
session/graph/queue discovery and graph/input/key parameter writes.
The control owner serializes all producer operations. The initial 6d
queue heuristic was replaced by explicit ingress capabilities in E2c1
(see 6.29). No physical source in this mode yet.
No public synth assets, instrument routes, generic Panic or dynamic
file I/O via HTTP. Live target discovery explicitly reports requested
values; 202 means queued only. No live mutable DSP reads. After
quiescence, a healthy run can save applied targets through the existing
staged replacement. Pending requests, transient signal data and
credentials are excluded. Unhealthy runs skip save. Common transport
and Meter are reused; the legacy and generic service loops will be
consolidated during application extraction rather than replacing
tested synth functionality in this increment.

### 6.27 Standalone application extraction (5.10.6e1)

grafited is now a session-only executable; --session is required.
apps/synth owns the former embedded polyphonic prototype, including
its factory, controller, MIDI sources, emergency control and WebUI,
built independently as grafite_synth. The application still hosts the
core in-process. No synth code or public frontend assets are compiled
into the generic host. Common foreground lifecycle (signal handling,
clock watchdog, serialized owner loop, transport degradation and
shutdown), options, local HTTP, JSON and metering are shared under
apps/common. Public asset authorization exemptions are supplied
explicitly by the synth application, not built into the transport.
Both optional targets can be built independently. Historical synth
regression names now execute grafite_synth. External sessionctl.py
uses only the documented session HTTP API and standard-library Python.

This is logical and executable separation, not yet generic composition
of the full polyphonic voice factory inside a daemon session. 6e2
addresses declarative polyphony and explicit MIDI/emergency/state
capabilities. 6e3 introduces independent orchestrated client examples
and a reusable client SDK, not a required second mode of grafite_synth.
No repository split, plugin ABI or live topology replacement yet.

### 6.28 Extension architecture and central orchestration

The agreed direction is two independent application models: standalone
applications own a local GRAFITE runtime; orchestrated clients delegate
DSP and synchronous routing to grafited while retaining application
logic and UI. Neither is required to implement both models. DSP module
providers are a third extension role, distinct from control clients.

Keep core independently usable; optional client SDK, plugin SDK and
plugin host have separate dependency boundaries. The native plugin
boundary should be C-shaped and versioned, with authoring wrappers;
evaluate established plugin standards before finalizing a custom ABI.
Unify provider registration transactionally, retain typed hierarchical
composition, explicitly model event capabilities and preserve one
producer per SPSC queue. First load trusted plugins at startup; later
catalog registration and graph activation are separate operations.
No live unloading in the initial loader. Central execution does not
provide native plugin fault isolation.

See [EXTENSION_ARCHITECTURE.md](EXTENSION_ARCHITECTURE.md) for the
2026-12-08 review, proposed contracts, client/resource lifecycle,
real-time constraints and validation gates. This is the authoritative
direction for subsequent extension work, not an implemented SDK or ABI.

### 6.29 Explicit event input capabilities (E2c1)

Node::event_input_capabilities returns typed setup-side MIDI and scalar
parameter capabilities for a local event input. Existing parameter
descriptors explicitly declare scalar control; a MIDI receiver opts in
independently. ModuleRegistry inspection validates agreement with the
descriptor schema, and ResolvedModule associates capabilities with
contract names. No duplicate provider metadata or JSON field is needed.

Graph boundary MIDI capability requires a nonempty fan-out and opt-in
from every direct destination. Parameter capability requires an explicit
public parameter exposure (the declarative builders verify the unique
direct receiver; the low-level Graph exposure remains an author contract).
Graph and symbolic session resolution share the boundary aggregation
rule. CompositeNode derives MIDI capability from its child graph and
checks it on rebuild, independently of parameter schema and RT reset.
PolyphonicVoiceNode declares separate MIDI and parameter inputs.
ResolvedSession owns graph/input capability metadata; each bound queue
references that boundary rather than a second contract.

The generic daemon constructs adapters only for advertised capabilities.
HTTP v1 retains the existing kind values raw_midi and parameter; adds
mixed and unclassified, plus explicit capabilities booleans. A queue
may have both adapters but only the serialized control owner may submit
through either. Unknown queues remain available to low-level code, but
no generic HTTP write protocol is exposed. MIDI denotes support for the
event family, not every MIDI message, native source or emergency action.
No event filtering, event-output contract, graph routing change, new
real-time lookup, physical producer binding, generic Panic or live
applied-state publication is introduced. Session schema 1 is unchanged.

### 6.30 Exclusive startup event source binding (E2c2a)

The generic daemon associates a local startup source index with an
existing MIDI-only session queue. It validates the complete binding plan
before adapter construction. Native and service adapters are separated;
a native-owned queue is not exposed as HTTP-writable. The platform MIDI
source borrows only its dedicated TimedMidiInput, connects after clock
publication, and stops before the audio driver. The existing session JSON,
SPSC runtime and processing path are unchanged. Mixed MIDI/parameter
queues remain service-owned. Multi-source arbitration, dynamic binding
and native device acceptance are separate work.

### 6.31 Bounded shared ingress (E2c2b)

EventIngress retains the existing primary binding API and explicit
additional sources receive independently owned SPSC queues. The serial
consumer captures each source write limit once and merges due events by
absolute frame, registration order, then FIFO. Late events retain their
original order at clamped offset zero. Saturation drops due events per
source without deferring them. The one-source drain path is preserved.
At most eight sources are allowed per input. The merge scans source heads
only while output space remains; after saturation it visits remaining
due items once. Work is O(S * (D + 1) + Q), where S is source count, D is
delivered events and Q is remaining due events. No allocation, locks,
waits or unbounded producer publication chasing. Snapshots are not a
global transaction. Source identity is not injected into MIDI payloads;
semantic note ownership and emergency behavior remain separate concerns.

## 7. Open decisions

Before extending beyond the monograph contract, resolve graph identity and
registration, external domain bus addressing, common block configuration,
mixing and event semantics, scheduling of graph-level cycles, runtime plan
replacement, and control-side lifetime/reclamation. Decide backend
generalization (including ALSA), device selection, multichannel I/O and
cross-domain bridges when requirements justify them. Multicore DSP
execution is an explicit future objective (section 6.15), but no
executor implementation, mandatory daemon, plugin ABI, or GUI toolkit
is selected here.
