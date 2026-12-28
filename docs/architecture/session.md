# Session definitions, composition and persistence

[Architecture overview](../ARCHITECTURE.md) · [Development](../DEVELOPMENT.md) · [Roadmap](../ROADMAP.md)

This reference describes the current implementation and its contract. Validation
records and earlier contracts belong to [history](../history/2026-12-08-pre-consolidation/MANIFEST.md)
and [STATUS](../STATUS.md). Future work belongs to the roadmap.

## Configuration and semantic identity

The session layer is setup-only. The static grafite::session target
provides the compiled codec and migration; typed definitions and
SessionBuilder remain header-only in grafite::core. SessionDefinition
contains schema version, identity/label, ProcessSpec, graphs, instantaneous
and explicit delayed domain audio routes, ordered logical input/output
bindings and named ingress
queues. Graphs declare modules, symbolic boundary ports, six typed link
categories and individual/bus parameter exposures. IDs are case-sensitive
ASCII 1–128 characters (first letter or underscore; subsequent letters,
digits, underscore, hyphen or dot). Labels are presentation strings.
Graph and queue IDs session-scoped, modules graph-scoped, ports per
kind/direction, bus IDs per direction. Declaration order preserved.
No numeric runtime ID, credential, active voice, native source or buffer
belongs to portable session/preset. No bitwise equivalence for arbitrary
reordered topology. See [format reference](../SESSION_FORMAT.md) for
schema, parsing/serialization and file guarantees. Schema 2 uses flat
identity fields, qualified symbolic endpoint strings and major.minor
contract strings. The C++ identities and endpoint structures remain
typed. The normal reader accepts schema 2 only.

ModuleContracts maps stable names to configured typed port indices;
complete port counts and unambiguous parameter keys/IDs must match
inspection. Provider owns semantic compatibility (defaults, units, port
order). One current contract per type. By default only exact versions
are accepted. A provider may explicitly declare a minimum supported minor
within its current major. All covered minors must preserve the complete
public symbolic surface (including options, ports and exposed parameter
keys), defaults, units and semantics. Additive public schema changes
require version-aware projection before claiming older-minor support.
Session-local composite recipes remain exact. See [extensions](extensions.md)
for coordinated ModuleCatalog and factory contract. SessionBuilder::resolve
converts symbolic references/config into RuntimeDefinition, logical bus
indices and exposed parameter descriptors/capabilities. build additionally
constructs a fresh prepared host; graph/domain validators remain
responsible for connection/cycle semantics. Caller retains definition,
chooses driver and controls replacement while stopped. Factories may
instantiate during inspection and again during construction; use
consistent configured interfaces. No live graph mutation. The optional
root delayed_audio_connections array maps qualified symbolic endpoints
and fixed frame delays to the typed domain routes. Domain validation
remains authoritative for cross-route constraints, storage limits and
instantaneous acyclicity. Only the declaration persists; reset and fresh
builds start with silent delay history. Preset overlays retain topology.

## Hierarchy and declarative polyphony

Session-local composite templates are fixed typed recipes, not installed
provider modules. Dependencies form an acyclic DAG; any declaration order
is valid. Default CompositionLimits: 64 templates, 8 nested levels,
16384 expanded structural units (nodes, declared boundary channels/ports,
links, exposures, voice physical slots). Unused templates are also
validated and compiled with session spec; setup resolution can prepare
candidate DSP nodes. Registry snapshots own recipes/dependency state;
no captured references to temporary registries. A resolved session owns
its augmented registry. Each created instance independent. Limits do
not bound arbitrary factory allocations, buffer bytes, CPU or deadlines.
No caching assumed; measure setup cost before optimizing.

Optional PolyphonyDefinition uses PolyphonicVoiceNode, not a second
allocator or scheduler. Expanded cost includes nominal plus reserve
physical slots; nominal 1..128, reserve 0..32. GraphBuilder populates
the prepared typed voice boundaries directly (no extra CompositeNode
or additional boundary copy per voice). Six mono controls and N-channel
audio plus mono completion (both outputs connected); completion semantic
and RT reset requirements in [DSP](dsp.md). A candidate child is compiled
and checked for RT reset before publication; pool preparation revalidates
each slot. Public parameter IDs generated from symbolic keys, translated
through voice buses; direct-only exposure/target forwarding rejects
ambiguity. Declarative templates may opt in to bus-qualified public keys
at setup, independent of collision occurrence and declaration order;
legacy local keys remain the default. Qualification changes only the
published descriptor, not the receiver ID, replay or processing path.
See [session format](../SESSION_FORMAT.md#declarative-polyphonic-templates)
for the naming and rejection contract. The setup reference is
VoiceInterface in voice_interface.hpp;
only grafite.voice.midi1 1.0 is supported, independently of the outer
module contract. Unknown types and all other versions reject before
factory construction, including unused templates. Schema 2 requires
the explicit voice interface reference; the reader and writer reject
unsupported references.
Configured nodes advertise input capabilities; graph/composite propagation
is described in [control](events-and-control.md). Session JSON unchanged
by startup native and merged bindings.

## Persistence and applied state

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
ADSR, LFO, dynamic oscillator, noise, signal enable, frequency source, pitch scale, crossfade, pitch modulation, modulation depth,
frequency tracking, SVF, modulated SVF, linear, nonlinear and oversampled ladder,
articulated/retrigger MIDI note controller, retrigger/switchable ADSR,
release mode and
PolyphonicVoiceNode expose the
authoritative applied target, not the instantaneous smoothed value.
RuntimeHost::stopped_parameter_target rejects running access and
resolves build-local graph/node IDs. capture_applied_state reads all
queue-bound exposed parameters (optionally one graph) only when
processing and producers are quiescent. Unsupported target access
fails; no defaults guessed. Pending events are not captured. Before
first processing even the initial queued values are not applied.
Generic live target snapshots use the prepared read-only handle and
bounded publication described in [events and control](events-and-control.md).
Snapshot availability does not change stopped capture/preset validation.

A preset is a sparse graph-local list of input/key/value and semantic
receiver (module identity, type, contract version, input port, unit).
Capture from quiescent applied state or explicitly supplied coherent
caller values. Caller owns provenance for supplied requested or
published live targets. A preset can be recalled on a different graph
or session with compatible symbolic receiver contracts and valid
ranges. Capture retains the definition's requested contract; recall
requires a same-major target requirement no older than the preset and
an actual provider supporting the preset's version. No implicit upgrade
of a session requirement or downgrade of a captured preset. with_preset returns a privately validated definition overlay,
without changing the original or active runtime. No generic atomic
live recall, event rescheduling,
voice history or topology replacement is implied. Preset JSON uses
format grafite.preset and its own schema version 2; shares bounded
parser and staged file I/O with sessions.

## Serialization boundary

The private UTF-8 JSON parser/writer is bounded and deterministic; parse
and semantic validation are separate, no DSP construction or runtime
I/O on audio thread. The authoritative limits, strict numeric conversion,
schema and staged file replacement are in [SESSION_FORMAT.md](../SESSION_FORMAT.md).
Explicit schema-1 migration is exposed by schema_migration.hpp,
implemented in the compiled codec, and available via the build-tree CLI. The normal runtime reader remains schema-2-only.
No untrusted factory sandbox, compatibility reader for unreleased tagged
format, automatic migration or crash durability. Generic daemon policy
limits are application-specific, not library schema guarantees.

## Guarantee boundary

| Guaranteed | Not guaranteed |
| --- | --- |
| Stable symbolic addressing and declared contract compatibility | Frozen schema/ABI or automatic migrations |
| Private setup candidates and structural budgets | Resource safety of arbitrary external factories |
| Initial parameter events and quiescent applied capture | Atomic live preset recall, queued = applied, transient state persistence |
| Session-local typed hierarchy | Live replacement, arbitrary voice interface or native hardware binding in JSON |
