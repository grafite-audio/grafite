# Events, clocks and control plane

[Architecture overview](../ARCHITECTURE.md) · [Development](../DEVELOPMENT.md) · [Roadmap](../ROADMAP.md)

This reference describes the current implementation and its contract. Validation
records and earlier contracts belong to [history](../history/2026-12-08-pre-consolidation/MANIFEST.md)
and [STATUS](../STATUS.md). Future work belongs to the roadmap.

## Absolute-frame scheduling and source ownership

ScheduledEventQueue is a fixed-capacity SPSC ring; exactly one producer
submits and one processing owner consumes. Acquire/release publication
uses lock-free indices. Accepted timestamps are nondecreasing absolute
FrameIndex values until stopped reset; equal frames preserve FIFO.
The original event offset is ignored. Invalid, out-of-order and full
submissions fail without overwrite or advancement of the watermark.
Explicit ordered submission floors a regressive frame at the last
accepted frame and reports correction only on success.

For a nonzero block [F,F+N), capture the published write limit once.
Due events map to block-relative offsets; future/end-boundary events
remain queued. Late events clamp to offset zero and are counted. Excess
due events are dropped and counted, never deferred to another block.
Zero blocks change nothing. Consumer discard_pending cancels the
published prefix including future events in O(1), retaining the
producer watermark and normal delivery/drop counters; later publication
survives. Statistics and reset require both owners stopped. Reset clears
pending events, counters and watermark.

EventIngress owns stable queue references and prebound graph input views.
add_input rejects duplicate destination bindings. add_source explicitly
adds another independently produced queue to an existing input, at most
eight queues including the primary. It clears ALL external event inputs
(including unbound) before draining each nonzero block. Attached ingress
is the exclusive writer; without it inputs are caller-managed. Owner and
ingress remain stationary and live until adapters stop. Reset together
with the owner if restarting the timeline.

For multiple sources the serial consumer acquires each source's write
limit once (not a globally atomic transaction), merges by original
absolute frame, registration order, then FIFO, preserving original
ordering even when late offsets clamp to zero. It scans source heads
while destination space remains and visits remaining due items once
after saturation, accounting per-source drops and lateness. Single-source
path retains direct drain. Work O(S*(D+1)+Q), S sources, D delivered,
Q remaining due events. No allocation, locks, waits or publication
chasing. Hardware and service have separate watermarks; no source
identity inserted into payloads and no automatic per-client note
ownership, note-loss recovery or arbitrary reorder. A node must honor
event offsets for on-time events to be sample-accurate.

## Processing clock and timed submission

ProcessingClock is opt-in single-writer/multi-reader publication of
monotonic nanoseconds and DSP frame, at equal sample rate. Lock-free
atomic fields and odd/even sequence give coherent bounded reads; a reader
never spins and can receive no observation during concurrent publication
or before first publication. Reset invalidates observation when quiescent.
Never read mutable frame counters from producers.

For anchor (t0,f0), map a monotonic timestamp t via
f = f0 + round((t-t0)*sample_rate/1e9) + lead_frames.
Check representability and timestamp distance (default 1 s); reject
out-of-range or absent snapshots. Lead is deliberate lookahead, not
hardware latency or a guarantee against lateness. Distance is not
snapshot age or device clock accuracy.

Direct process calls publish at each nonzero block entry. Drivers
splitting a rendering request pair begin_render_batch(time) and
end_render_batch(), serialized, non-nested. Publish once before the
first subblock and retain its anchor; drain each subblock at its actual
position. Decorators forward hooks, default hooks no-op. No clock call
for unbound ingress or zero blocks. PlanarOutputRenderer checks views
before opening a batch. Shared steady_clock is a processing-entry epoch;
its real-time behavior is platform-dependent. A driver may supply a
timestamp in that epoch. CoreAudio native presentation timestamps
are diagnostics only; ALSA partial writes do not republish time.
No calibrated hardware rate, physical latency or DAC compensation.

TimedMidiInput validates complete MIDI 1.0 short messages (supported
channel voice and system common/realtime, status/length/data bytes),
maps via clock, then submits MidiEvent. Distinct outcomes: accepted,
invalid_message, clock_unavailable, timestamp_out_of_range, full,
out_of_order. Strict submit rejects regressive frames; submit_arrival
preserves receipt order, submit_ordered takes a coherent packet
snapshot and original timestamp. Both ordered paths report adjustment;
no retry or sorting. Native packet parsing belongs to [backends](backends.md);
no running status, SysEx or MIDI 2.0 in this portable adapter.

## Scalar parameters

A ParameterId is nonzero uint32 scoped to one event input, not a global
ID or storage index. ParameterDescriptor declares stable ID/key,
presentation label, native unit, finite min/max/default. IDs and keys
unique within input; reject invalid descriptors and out-of-range values
rather than clip. ParameterBank is optional node-owned fixed schema and
dense values; bounded local ID scan, no graph lookup, processing-owner
mutable state; reset restores defaults. Node::parameter_descriptors
exposes immutable metadata, default empty. An empty choices vector is a
continuous interval; otherwise it contains 2..32 strictly ascending
int32 values with unique, stable ASCII symbolic keys (1..64 bytes,
letter/underscore first, then letters/digits/underscore/hyphen/dot).
Bounds equal the first/last choice and the default is a member.
Acceptance is exact membership, including at the receiver; no rounding
or implicit quantization. Numeric codes and meanings are part of the
module contract and must remain stable for compatible versions. No
event layout change, generic automation/curve API or automatic smoothing
of choices. A node defines its own transition policy.

ParameterEvent carries uint32 ID and binary64 value, 12 little-endian
bytes; make_initial adds a 13th byte (1) for immediate initialization.
No zero IDs or nonfinite values. This is internal Event representation,
not IPC or persistence. On-time updates precede the addressed sample;
equal-offset last valid update wins. Nodes define supported semantics.
Graph::expose_parameter is explicit public metadata, not routing or
proof of compatible semantics. Author connects correct receivers or
translator, intentional fan-out possible at low level. Composite
exposes only declared child descriptors, freezes per-input schema
including defaults across preparation. No implicit ID remap.

External addresses combine graph/event input and ParameterId (symbolic
graph/input/key in session). io::ParameterInput owns an immutable
descriptor copy, validates native-unit values, submits by frame or
strict/ordered timestamp with explicit lead and adjustment. Distinguish
unknown ID, out of range, clock unavailable, time range, full and
out-of-order. Accepted is queued, not applied. MIDI and parameter
adapters can share a queue only on the same serialized producer.
Voice parameter routing requires identical discrete choice lists and
does not implicitly reinterpret codes. Linear/logarithmic MIDI CC
interpolation accepts continuous destinations only; discrete mappings
require a future explicit selection policy.

ParameterSmoother is fixed-state linear ramp ceil(seconds*sample_rate)
samples, updated on event sample, exact target at sample N. Retarget
from current effective value; identical target does not restart.
Zero duration preserves steps. Gain, SVF base cutoff/Q, modulation
depth and poly master gain opt in. CV/pitch remain unsmoothed;
ADSR stage entry and LFO rate retain their own semantics. Initial
events request immediate restoration, not automation.
Optional monophonic velocity smoothing affects legato return/selection,
not new attacks or all-sound-off; release retains velocity target.
See [DSP reference](dsp.md) for voice replay and mix semantics.

## Input capabilities

Node::event_input_capabilities declares MIDI independently of scalar
metadata. Default MIDI false; parameter flag follows descriptor schema.
ModuleRegistry inspection checks consistency; ResolvedModule maps by
contract name. A graph input advertises MIDI iff nonempty fan-out and
every direct recipient advertises it; scalar capability requires
explicit public exposure. Declarative builders verify a single direct
receiver; low-level author contract remains. Composite derives MIDI
from child, checks schema on rebuild, independent of RT reset.
PolyphonicVoiceNode has separate MIDI/parameter inputs.
ResolvedSession holds graph/input metadata. No extra JSON declaration,
event filtering or inference from names. MIDI family capability is not
all messages, source ownership or generic panic support.

## Emergency ownership

Explicit module all-sound-off and cancellation of MIDI-only ingress
are separate processing-owner operations; see
[service contracts](services-and-applications.md). Queue cancellation
uses the existing discard_pending consumer primitive independently
for each native/service source. It neither resets producer watermarks
nor guarantees that later publications cannot reach the same block.
No cancellation of mixed parameter/MIDI inputs or automatic inference
of module emergency semantics from event capability.

## State publication and applied targets

LatestSnapshot<T> is SPSC latest-value triple buffering: three separate
payloads prepared outside DSP, one acquire-release exchange of lock-free
32-bit index/dirty word for publication; reader exchanges front/middle
only when dirty. Front stable until next read; producer back private.
Intermediate publications may be skipped, not an event log. No allocation,
spin or wait on publication. No shared mutable payload storage, no
retained producer reference after publish or reader reference after
next read. Quiesce before destruction/ownership migration.

PolyphonicVoiceNode enables state publication before prepare. Fixed-shape
payloads include stable IDs, parameter targets, effective master gain
(not child smoothed values), logical voices, physical graph IDs, residual
and attack lengths, auxiliary tails/frozen controls, sustain/wheel/bend,
allocator counts/debt and overlap diagnostics. Publish after nonempty
process; reset publishes marked initial state frame_end=0; sequence
increases across stopped reset/reprepare, graph IDs local to prepare
epoch. Mailbox stable across stopped reprepare; frame_end exclusive.
Single consumer; fan out copied snapshots off processing thread.
Disabled by default, bounded by parameters/nominal/reserve/debt capacity.
Node::parameter_target is optional stopped/processing-owner inspection,
not concurrent access; prepared overrides must be bounded, nonblocking
and allocation-free. RuntimeHost can bind a narrow read-only parameter
handle at setup, checking the descriptor and returning nullopt for
unavailable, nonfinite or out-of-range values (including nonmembers
of discrete choices). The prepared handle copies only bounded numeric
choice codes, not strings, and reads without allocation. CompositeNode resolves
child receiver pointers during preparation rather than scanning child
nodes on each read. Generic grafited publishes a coherent fixed-shape
session snapshot at a bounded sample-domain cadence via LatestSnapshot;
see [service contracts](services-and-applications.md). The snapshot is
not a command acknowledgement or an instantaneous smoothed value.

## Guarantee boundary

| Guaranteed | Not guaranteed |
| --- | --- |
| Bounded independent SPSC queues and deterministic captured-prefix merge | Global snapshot across producers or per-client note identity |
| Coherent clock observations with checked nominal mapping | Physical MIDI-to-DAC latency or absolute timing calibration |
| Explicit scalar and MIDI capabilities | Generic emergency/reset semantics inferred from MIDI |
| Bounded latest-value publication for supported nodes and generic session targets | Every intermediate state, multi-reader direct access, per-command applied acknowledgement |
