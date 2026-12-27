# Services and application hosting

[Architecture overview](../ARCHITECTURE.md) · [Development](../DEVELOPMENT.md) · [Roadmap](../ROADMAP.md)

This reference describes the current implementation and its contract. Validation
records and earlier contracts belong to [history](../history/2026-12-08-pre-consolidation/MANIFEST.md)
and [STATUS](../STATUS.md). Future work belongs to the roadmap.

## Independent executables

Optional grafited requires --session; registers built-in catalog,
resolves a trusted local file, constructs RuntimeHost and producer
adapters. No synth-specific factory, instrument routes or frontend assets.
SessionNullDriver is software paced with preallocated zero logical inputs
and discarded outputs, including heterogeneous bus widths. Native
CoreAudio/ALSA playback requires one logical output bus. Logical
inputs receive silence from a prepared SilentInputProcessor by default;
no physical input is opened without explicit capture binding.
The physical output is stereo; without explicit mapping the logical
bus must be stereo. The optional prepared output router follows mute,
selects two logical channels (duplicates allowed), and preserves logical
bus discovery and upstream diagnostics. No mixing or implicit gain.
See [generic daemon guide and API](../GRAFITED_SESSION.md) for options,
limits, source discovery and routes. Requested scalar targets and
periodically published applied targets remain distinct; healthy
quiescent save captures actual applied values. Explicit module and
queue emergency operations are available. Live topology replacement
is not supported.

Standalone grafite_synth owns the former prototype: local C++ instrument
factory, polyphonic state/CC mapping, native MIDI, demo, emergency control
and browser UI. Independent build flags GRAFITE_BUILD_DAEMON and
GRAFITE_BUILD_SYNTH; neither application requires the other. Shared
recipes/helpers under apps/common/synthesis, lifecycle, options, HTTP,
JSON and Meter under apps/common; no examples dependency for applications.
Internal helpers are not a public library SDK.

Both run in foreground until SIGINT/SIGTERM, explicit duration or HTTP
shutdown. Require initial clock publication and watchdog for stale clock;
attach native MIDI afterwards, stop producers before audio. Native
backend unavailable -> explicit error (no silent null fallback). Null
worker is software pacing, not a physical clock. State reads only on
control owner or after stop as appropriate. Health diagnostics are not
proof of audible output or hardware deadline; no OS daemonization or
automatic restart. No guarantee of draining musical releases or pending
future events on shutdown.

Native input in grafited is a startup-only host binding, not a musical
parameter: the default remains prepared zero input with no capture
device. An explicit CoreAudio or ALSA mono binding uses the respective
capture and playback backend contracts, with a prepared SPSC/SRC bridge and a
single playback-owned timeline. See [backends](backends.md#explicit-native-input-binding-in-grafited)
and the [daemon guide](../GRAFITED_SESSION.md#opt-in-coreaudio-input-experimental).
The binding is not saved with a session or preset and does not change
client discovery or control. ALSA input PCM selection is separate
from playback PCM selection.

## Generic control ownership

All handlers run on the single control owner. The internal SessionControl
facade translates symbolic parameter/MIDI commands, mute and scoped
emergency requests/state into typed results without HTTP or JSON.
The generic v2 adapter is the sole wire interface; explicit generation-bound
shutdown remains the control-loop lifecycle operation outside the command ledger.
SessionControl borrows prepared resources and is not a public SDK or
a new producer. It also exposes owning typed status, session, bus,
graph, module, queue and parameter descriptors; the HTTP handler does
not receive runtime or DSP decorator references. Clock anchors remain
observations, not DAC time. Parameter reads consume one existing
applied snapshot and copy values on the control owner; requested
targets are separate and successive reads need not share a sequence.
v2 reads copy only the
requested page with bounded descriptive metadata and JSON output.
Transport statistics remain adapter-local. See [control protocol](../CONTROL_PROTOCOL.md).

The generation-scoped admission path is the sole generic wire mutation path.
A POSIX run generates 128 random bits before starting processing,
independent of discovery and bearer authentication (including explicit
token mode). The one-shot clock epoch is 1, scoped to this generation.
A typed command envelope selects a symbolic parameter, MIDI queue,
mute, module Panic or queue cancellation; stale generation rejects all
commands, stale clock epoch rejects timed commands. The v2 adapter
exposes this admission contract.
For timing, map one clock observation to the control owner's monotonic
receipt time with zero lead and existing one-second extrapolation
bound. The inclusive admissible window is estimate + three max blocks
through estimate + ceil(2 * sample_rate) frames; overflow rejects.
Absolute submissions outside the window or below the producer watermark
reject; arrival submissions floor to the watermark, also subject to
the horizon. Both use strict frame submission on the same producer
queue. A receipt records actual scheduled frame and correction, never
per-event execution; a consumer may still clamp or drop late events.
Cancellation does not reset the watermark. Parameter requested values
update only on successful admission. Payload/domain validation and
clock/window rejection are distinct.
The new internal sequenced submission path checks generation and an
explicitly registered stream before admission. Stream IDs monotonically
increase from one and never recur within the run. At most 32 streams
retain 64 outcomes each in a preallocated ring; canonical keys follow
the existing case-sensitive ASCII grammar (128 bytes maximum). Signed
numeric zero is canonicalized; nonfinite values, invalid key grammar,
and MIDI sizes outside 1..3 are malformed before sequence consumption.
Valid size with invalid MIDI message is a domain rejection. Wire
parsing and authentication precede this service; v2 capabilities,
stream lifecycle and sequenced submission expose it. A well-formed next sequence reserves its slot and is
consumed before calling admission, including domain rejections. An
exact replay returns the same outcome, not a new DSP submission.
Conflicting payloads, gaps and evicted outcomes reject. Idle expiry
after 120 seconds is lazy on ledger operations; successful registration,
new admission (including rejection) and exact replay set activity.
Invalid requests do not extend expiry. Close/expiry release only ledger
state, not graphs, notes or queues. An unexpected admission exception
retains an indeterminate outcome and faults the stream for new commands.
No persistent execution guarantee; the ledger is not authentication.

Session queue kinds
raw_midi/parameter/mixed/unclassified reflect actual graph capabilities.
Unclassified queues have no HTTP adapter; mixed service adapters share
one serialized primary queue. --midi-source requires a MIDI-only queue,
replaces service MIDI producer with exclusive native source (v2 MIDI
commands receive a retained domain rejection, native_midi_owned).
--merge-midi-source retains the primary service queue and adds
independent native queues, supports MIDI-capable mixed inputs. Source
indices globally unique within startup plan; exclusive/merged conflict
rejects; no live bind/hotplug. Service source precedes ascending native
indices at equal frames. Bounds and API details in daemon guide; merge
mechanism in [control reference](events-and-control.md).

## Independent subtractive panel

E4e provides an example application distinct from both executables.
The browser is presentation only, with a private same-origin local
adapter in the Python application. A single worker owns synchronous
SDK operations and the independent instrument controller. The
adapter never exposes daemon bearer credentials or executes DSP.
The private adapter is not another public daemon protocol, remote
service, or extension of the session schema. The application has its
own complete musical-unit patch format; recall submits existing scalar
commands sequentially, with generation and partial-admission reporting.
Capture uses one full applied page. Neither is a generic live batch,
nor changes canonical prepared presets. See the
[instrument guide](../../examples/instruments/subtractive/README.md#independent-local-browser-panel)
for launch, lifecycle and safety boundaries.

## Local host policy

An explicit grafite.host v1 file provides machine-local defaults for
both services, overridden by CLI. It is not a session or preset and
contains no credentials. MIDI selectors are resolved at startup using
CoreMIDI UID, exact name or explicit index; ALSA has no promised
persistent Sequencer ID. Requested ALSA PCM sizes remain separate
from DSP block size. CoreAudio retains default output selection.
See [host configuration](../GRAFITED_SESSION.md#machine-local-host-configuration)
for the exact format, precedence and limitations.

## Local HTTP transport

POSIX opt-in IPv4 loopback listener (port 0 ephemeral), no listener by
default. Automatic discovery generates a 256-bit bearer from the OS
random source. Explicit GRAFITED_TOKEN 32..128 URL-safe ASCII characters
retains manual mode without publishing a descriptor. Exact Host 127.0.0.1:PORT; if Origin
present it must match http://127.0.0.1:PORT. Bearer auth on API; no CORS,
cookie or URL credentials. Explicit standalone immutable asset exemptions
only. Local development interface, no TLS, multi-user isolation or
remote access; do not proxy/port-forward. SO_REUSEADDR not SO_REUSEPORT;
concurrent live bind fails, no silent fallback.

Automatic discovery is shared by both executables and confined to the
service owner (no DSP work). See [runtime discovery](../GRAFITED_SESSION.md#automatic-local-discovery-posix)
for the file, lock, validation and client selection contract. A new
instance has a new token and independent listener. Client reads are
anchored to a validated directory descriptor and a no-follow file
descriptor. Live lock probe is not a guarantee against listener
closure immediately afterwards; stale records are ignored and
never used as a fallback credential. No security claim against
processes running with the same effective UID, privileged users or
untrusted parent filesystems. Manual mode remains explicit; browser
bootstrap is not yet implemented.

HTTP/1.1 subset GET/POST, standalone empty body, opt-in JSON POST body on exact
routes (generic v2 stream open/close, commands and shutdown), strict ASCII
target/header grammar.
No transfer/content encoding, Expect, Upgrade, keepalive, pipelining,
percent encoding or duplicate headers. Header 8192 bytes, body 8192,
target 512, encoded response 65536 (cap before concatenation). JSON no-store and
Connection: close. Eight fixed peer slots and backlog eight; rotating
service order, one bounded recv (4096) and send (8192) per slot visit.
Service existing peers before at most four admission attempts.
250 ms absolute request deadline including body, separate 1 s response
deadline. Header parsed once and authenticated before remaining body;
header_timeouts retains its legacy name and counts incomplete requests. At capacity,
replace oldest empty peer at least 50 ms old only after accepting and
configuring replacement; never evict partial or prepared response.
Resource exhaustion backs admission off 50 ms without blocking.
Transient peer errors consume budget; config failure closes that peer.
Requests dispatch in service order, not globally in arrival order.
No guaranteed progress if all slots are occupied until release/deadline.

Shutdown command stops admission, discards incomplete requests without
handlers and drains prepared responses within existing deadlines.
Signal/timeout stops immediately. Unexpected listener failure/standard
exception disables HTTP, not audio; accepted shutdown honored. Startup
errors fatal; eventual unsuccessful exit for requested transport failure,
reported separately. No socket thread or RT network work. See service
code and [daemon API](../GRAFITED_SESSION.md) for resource-specific routes.

## Output protection, capture and profiling

OutputProtectionProcessor is optional outer decorator forwarding render
batch hooks. Validate writable layout, replace NaN/Inf with zero, hard
clip finite samples outside [-1,1] in active region only. Count clipped
samples, replacements and invalid blocks after stop. Service defaults on
(including null), explicit --output-protection=off bypass. Raw metering
inside protection boundary: nonfinite raw values still mark unhealthy.
No limiter, acoustic safety or loudness guarantee. Offline graph values
unmodified unless explicitly wrapped.

Optional SignalCapture is a private null-backend-only decorator inside
the raw meter/protection/mute boundary, after applied-state publication.
It preallocates at most 16 MiB of sample storage, retains a contiguous
frame-zero prefix without overwriting it, and exports raw float32
little-endian logical output buses only after synchronous stop/join.
No live reads, stream transport or extra processing thread. See the
[daemon guide](../GRAFITED_SESSION.md#bounded-null-backend-diagnostic-capture-experimental)
for the experimental CLI and export format.

ProcessingProfiler records bounded elapsed-time samples plus whole-run
totals and maxima, per-call nominal frame budgets, and over-budget counts.
ProfiledAudioProcessor decorates any AudioProcessor, independent of engine,
graph and backend. The audio path writes preallocated memory; summary()
sorts copies only after stop. Quantiles use nearest rank over the retained
prefix (capacity default 65536), not a rolling sample or whole-run estimate
if truncated. Mean load is total elapsed divided by total nominal budget.
Wall time includes scheduler preemption and timing overhead; nominal budget
exceedances are not measured hardware deadline misses or XRUNs. No platform
real-time clock guarantee. Native profiling wraps adapter and meter; offline benchmark wraps
adapter only, excluding external event preparation.
VoiceAllocator counts accepted allocations, cap rejections, valid Note Offs,
stale/unmatched Note Offs, steals and peaks of active/occupied slots. Counters
reset with allocator reset, not CC120/123; final state inspected after stop.
No note allocation policy change.

## Generic host output gate

grafited applies a final OutputMute decorator after raw metering and
optional OutputProtectionProcessor. It validates configured bus counts,
widths, layouts and maximum block before forwarding; invalid requests
silence available output prefixes, do not advance DSP or acknowledge
a mute, and count separately as unhealthy. Render hooks forward.
No additional buffering, allocation, locks or clock calls.

One serialized control writer publishes a packed lock-free uint32
generation/target word. The processing owner samples it once per
valid nonzero block; transitions from the current gain, use one gain
per sample across all buses and reach the target after ceil(5 ms *
sample rate) frames. A reversal restarts the fixed-duration ramp
from current gain. Stable unity is transparent; stable mute writes
exact zero including nonfinite samples. During attenuation nonfinite
values are zeroed even if optional protection is off; upstream raw
meter still reports them. DSP runs regardless of mute, including
zero-output event-only sessions. A separate atomic completion word
is published after the full software block completes the captured
target. Intermediate requests may be superseded; repeated target is
idempotent, IDs never wrap (exhaustion rejects). Control state reads
are serialized. No output acknowledgement on zero or invalid blocks.
See [daemon API](../GRAFITED_SESSION.md) for wire fields.

This is host output gating, not module Panic or cancellation, and
does not affect queues, targets, clocks or DSP state. No hardware
buffer flush, persistent mute state or DAC silence deadline. Standalone
synth behavior is unchanged; shared helper is internal application
support, not a frozen public core interface.

## Scoped emergency operations

Prepared Node implementations must explicitly opt in to emergency all
sound off, independently of supports_realtime_reset and MIDI. A narrow
setup-bound RuntimeHost handle exposes only the processing-owner
operation, not mutable node access. PolyphonicVoiceNode delegates to
its existing emergency method, terminating active slots and tails,
clearing sustain and preserving patch targets. No automatic propagation
through ordinary composite nodes or arbitrary graph-level reset.

The generic daemon prebinds supported module targets and MIDI-only
queue groups, including merged sources. Requests publish per-resource
lock-free uint32 IDs and a dirty flag from the serialized service
owner. On a valid nonzero block the processing owner captures the flag
once, scans bounded preallocated resources, cancels captured prefixes
before applying captured module operations, then runs the host.
Only after processing does it publish each completed resource's
coalesced ID and cumulative operation/cancellation counters through
LatestSnapshot. No new graph lookup, queue producer, allocation, wait
or retries in processing. A request racing the scan either executes
there or is observed in a later scan. The outer output gate validates
blocks before forwarding to this internal decorator. IDs exhaust
rather than wrap. No generic graph/global Panic or atomic combined
cancel+panic. See [daemon API](../GRAFITED_SESSION.md).

## Generic applied-state publication

SessionAppliedState is an internal one-shot processor decorator around
SessionEmergency and the host, upstream of Meter/protection/output
mute. It prebinds exposed scalar readers and a fixed triple-buffer
payload for all session graphs, at most 2048 expanded targets. It
observes the actual exclusive DSP frame after processing. Zero and
rejected blocks do not advance publication. First valid block publishes,
then at a sample-domain cadence of ceil(0.05 * rate) frames rounded
up to a completed block boundary. No timer/thread, allocations,
network calls or symbolic lookup in processing. No getter invoked on
the service owner. Use one snapshot per response. Unknown/nonfinite/
out-of-range target values are unavailable, not defaults; stopped
persistence remains independent. See [events and control](events-and-control.md)
and [daemon API](../GRAFITED_SESSION.md).

## Standalone instruments and browser

The standalone synth has a fixed startup registry, not a general graph loader. --instruments=1..4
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

The standalone v1 resource URLs /v1/instruments/ID/{parameters,state,notes,panic}
now resolve ID against the registry (404 for invalid/unknown IDs).
GET /v1/instruments lists all instruments, their graph ID, voice
capacity, channel and virtual_midi/parameter_control capabilities.
GET /v1/status includes instrument_count and graph_count; legacy
channel/virtual_midi/parameter_control describe instrument 1. No mixer API.
Each resource snapshot is coherent, not one globally atomic capture.
All instrument routes remain standalone only. 202 means queued, not
applied. Errors: 400 syntax, 401 auth, 403 Host/Origin, 404 unknown,
405 method, 409 ownership/order, 422 range, 429 full, 503 clock/time range.
See the [standalone guide](../guides/standalone.md) for commands.

Standalone scoped/global Panic is independent of MIDI producer capacity.
The control owner atomically ORs resource bits into a lock-free mailbox;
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

The browser is an application-specific controller, not Web Audio DSP.
Embedded immutable HTML/CSS/JS with no runtime framework/CDN, exact
public same-origin asset routes /, /synth.css, /synth.js, no arbitrary
filesystem serving. Host/Origin checks, CSP same-origin, frame/form
restrictions, no-referrer/no-store. Token only in JS memory, not browser
storage/cookies/URL/HTML. One request outstanding, bounded 128 note
backlog, notes/panic priority, coalesced latest-value parameters and
approximate 10 Hz polling. Local pointer/keyboard held note deduplication;
release/cancel/blur/visibility loss best effort. Overflow schedules
panic, no blind mutation retry; uncertain writes lock input until explicit
panic/reconnection. Three-octave C3–C6 virtual keyboard, two QWERTY
rows C4–B4 and C5–C6, opaque monitor-only keys, disabled virtual notes
when physical/demo owns queue. Selector freezes input, drains old
releases/commands then reads new schema/state; failed write retains
original uncertainty, failed read retains prior selection. 202 is not
DSP barrier; release tails may continue. No per-client note leases or
atomic global snapshots. UI target/effective gain is not output RMS.

## Guarantee boundary

| Guaranteed | Not guaranteed |
| --- | --- |
| Independent generic and standalone executables | Generic synth GUI or universal module Panic |
| Serialized bounded local HTTP handling | Production remote HTTP, multi-user authorization or realtime latency |
| Output protection and explicit diagnostics | Limiting, hard deadlines or safe acoustic level |
| Standalone Panic acknowledgement; generic scoped Panic and MIDI-only prefix cancellation | Generic global Panic or cancellation of later native publications |
| Generic host-wide latched output mute and bounded applied scalar snapshots | DAC silence deadline, per-command applied acknowledgement or instantaneous smoothed values |
