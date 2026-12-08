# Portable core and graph execution

[Architecture overview](../ARCHITECTURE.md) · [Development](../DEVELOPMENT.md) · [Roadmap](../ROADMAP.md)

This reference describes the current implementation and its contract. Validation
records and earlier contracts belong to [history](../history/2026-12-08-pre-consolidation/MANIFEST.md)
and [STATUS](../STATUS.md). Future work belongs to the roadmap.

## Responsibilities and ownership

The C++20 portable core defines Node, ProcessContext, typed ports, Graph,
CompiledGraph, AudioBuffer, events and Engine. No native device, server,
UI, file parser or application dependency belongs to the DSP execution
abstractions. A Graph owns its node topology until compile consumes it.
Graph compilation validates endpoints and acyclicity (both audio and event
edges), orders nodes topologically, prepares nodes, and resolves buffers
and connections. CompiledGraph owns prepared nodes, graph boundary
storage and bindings. It receives the absolute frame position from its
caller, not an independent clock.

Engine exposes one graph through an owned ExecutionDomain, maintains the
domain's timeline through delegation, and retains its original single-graph
facade. ExecutionDomain coordinates multiple graphs (see
[runtime](runtime.md)); hierarchy within one graph is a different concept.

AudioBuffer owns planar sample storage; mutable and const views borrow it.
Views require valid allocation extent, lifetime, layout, stride and
nonaliasing where writable buses require it. Metadata checks cannot prove
caller-owned storage extent or disjointness. Only the active prefix of
each channel is meaningful. Audio and event streams are separate, sharing
the same sample timeline. ProcessSpec defines sample rate, maximum block
size and maximum events per port. ProcessContext is valid for one block;
never retain it or its block-local views. Nodes use the portable context
rather than a hardware API; internal sample representation is distinct
from external device formats. Media transport and future triggers or
application-specific event families are separate semantic contracts,
not implicit features of the current MIDI/parameter adapters.

Graph is nonmovable; compilation consumes node ownership. Compiled graphs
are movable when no stationary borrower is active; ownership-transferring
moves and stopped reset preserve underlying buffer storage. Destruction or
replacement invalidates borrowed views. Prepare, resolve, reset (except
explicitly advertised RT reset), moves and destruction require quiescence.

## Block processing and boundary validation

Zero-frame processing and clearing are no-ops; public Engine,
ExecutionDomain and CompiledGraph operations reject oversized blocks by
doing nothing, before state or buffers are modified. Internal Node and
ProcessContext preconditions remain explicit. For legal nonzero blocks
each node executes once at its graph's absolute starting frame; node
audio outputs are cleared only over the active prefix. External inputs
are caller-cleared/fill-complete, not silently cleared in process().
Unconnected audio inputs and outputs resolve to silence. There is no
implicit extra block delay.

AudioBuffer rejects size multiplication overflow. The external adapter
checks bus counts, frame bounds, channel counts, pointers, capacity
and representable stride/offset before copying or draining. Invalid
nonzero requests increment stopped diagnostics, leave the DSP timeline
and event queues untouched and clear the available prefix of individually
valid output views; invalid views are not dereferenced. Ring buffer
adapters and transfers perform analogous metadata checks within their
own boundary contract. An explicitly opened render batch may already
have published a clock anchor before a subblock is rejected.

## Event boundaries

GraphEventInputId and GraphEventOutputId are distinct from audio IDs and
from each other. GraphEventPort names are unique within each event
direction; audio/event names may coincide. All graph boundary IDs share
the graph-local allocator. Node inputs and external outputs have one
source, fan-out is allowed. Internal audio and event dependencies take
part in graph compilation. External event input storage has fixed
ProcessSpec::max_events_per_port capacity. Resolve EventBufferView at
setup, clear before filling each nonzero block. push returns false on
capacity exhaustion; it does not sort, merge, translate or filter events.

Valid offsets are nondecreasing and in [0, frames). Graph validates each
external input and produced node output once per block; a malformed
sequence is discarded before fan-out and counted by the quiescent
invalid_event_sequences counter (reset clears it). Equal offsets retain
order. Payload semantics are receiver responsibilities. Direct Node
callers must uphold the same timing contract. Event outputs reference
producer storage or immutable empty storage; obtain a fresh const view
after processing, since const views capture size. Reset does not replace
storage; external inputs are cleared by the caller before reuse.

## Composite graphs

A CompositeNode exposes the child graph's audio and event boundary in
declaration order within each typed direction. Structural ports freeze
at construction. CompositeNode::GraphFactory is a copyable
std::function<std::unique_ptr<Graph>()> returning a fresh nonnull graph;
it runs for schema discovery and each prepare. Captured configuration
must outlive the node. Separate instances own independent state.

Reprepare builds a candidate before publishing, retaining the old
prepared graph if factory, schema validation, compilation or binding
fails. Success starts fresh child state. A replacement must reproduce
type, direction, order, name, audio channel counts, explicit parameter
schema (including defaults) and MIDI capability. Numeric port IDs and
cross-direction declaration order need not match. Do not retain child
references across reprepare.

The child compiles with the parent's full ProcessSpec. Prepared
bindings copy valid audio and event sequences into child inputs, execute
at the parent's absolute frame position, then copy audio/events back.
Offsets/order are preserved; valid equal capacities suffice. These are
bounded copies, not zero-copy; no additional block latency, graph
lookup, allocation or lock. Unconnected ports, variable/zero blocks
and stopped reset follow ordinary graph semantics. A zero-frame call
is a no-op even before prepare; reset before prepare is safe.
Nonzero calls require prepared state. Child reset propagates; RT reset
is advertised only if supported recursively by the prepared child.
A composite is an indivisible vertex for its parent's scheduler.
Finite nested ownership is allowed; recursive factory construction,
flattening, cyclic scheduling and live topology replacement are not.

## Guarantee boundary

| Guaranteed by the contract | Not guaranteed |
| --- | --- |
| Prepared serial acyclic graph execution; one sample timeline | Arbitrary concurrent process/reset/inspection |
| Bounded storage and no allocation by graph processing | Safety of an arbitrary third-party Node |
| Active-prefix processing and validated event timing | Memory extent or safety of invalid caller-owned views |
| Composite same-block processing and independent instances | Zero-copy flattening, feedback or live replacement |
