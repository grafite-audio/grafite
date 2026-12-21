# Audio and MIDI backends

[Architecture overview](../ARCHITECTURE.md) · [Development](../DEVELOPMENT.md) · [Roadmap](../ROADMAP.md)

This reference describes the current implementation and its contract. Validation
records and earlier contracts belong to [history](../history/2026-12-08-pre-consolidation/MANIFEST.md)
and [STATUS](../STATUS.md). Future work belongs to the roadmap.

## Portable interfaces and native lifetime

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
| Lifetime | start/stop, restartable | one-shot finite or continuous, start/wait/stop | synchronous run to EOF |
| DSP-facing layout | planar Float32 | planar Float32 | planar Float32 |
| Diagnostic access | atomic snapshots | after join, selected atomic flags | offline |
| Hardware ownership | AudioUnit | ALSA PCM | none |

Lifecycle and teardown are control-side operations. Borrowed processing
targets outlive active backends. Do not equate ALSA transfer completion
with drain completion or CoreAudio stop. Do not force file I/O into a
native streaming lifecycle. No abstract AudioBackend base or generic
device-ID scheme is introduced yet. A common configuration descriptor
does not imply interchangeable start/stop semantics.

OutputChannelRouter adapts one prepared logical output bus using the
existing ChannelRouting selection primitive. Input views pass through
unchanged; output shape is validated before calling the inner processor.
A valid block invokes the inner processor once, then copies selected
samples from preallocated scratch. Invalid nonzero output metadata
silences available prefixes, increments a quiescent diagnostic, and
does not invoke DSP. Zero frames do nothing; render-batch hooks forward
unchanged. No implicit mixing, gain or SRC.

SilentInputProcessor adapts a playback-only driver to an inner
processor with declared logical input buses. It owns fixed, immutable
zero-filled planar storage, rejects nonempty external inputs or blocks
above the prepared maximum, and forwards valid blocks and render-batch
hooks. Output validation belongs to the inner processor. No allocation
during processing, capture opening, acquisition, or shared mutable
state. Use quiescent invalid-block diagnostics.

Portable contracts, adapters, FIFO, routing, SRC and WAV utilities
remain in include/grafite/io. Concrete public backend declarations
are organized under include/grafite/backend/{coreaudio,alsa,file}.
Native ALSA implementation files remain under src/backend/alsa;
CoreAudio and file drivers remain header-defined for now. Namespaces,
class names, signatures, CMake targets and optional platform dependencies
are unchanged. Legacy CoreAudio/file io headers and bare ALSA headers
forward to the canonical public headers. The existing ALSA target still
exports its source include directory for compatibility. The portable package excludes native headers and
legacy native shims;
native builds use the source repository. The unused generic backend stubs
are not part of an implemented abstraction.

CoreAudio start/stop are control-thread operations; a successful stop
quiesces callbacks, not a drain promise. Repeated start while running
and stop while stopped are no-ops; an existing unit can be restarted.
Its diagnostic counters are cumulative over the object's lifetime.
ALSA capture/playback are one-shot objects with finite or continuous
limits; wait joins a started worker without cancellation, stop requests
cancellation and joins, and stop before start makes subsequent start
invalid. A continuous stream must normally be stopped, not waited on
indefinitely. Neither wait nor the transfer_finished flag is a general
running-state API.
Inspect full diagnostics only after join; playback can drain on
natural completion, while cancellation discards queued audio.
FileAudioBackend runs synchronously to EOF using its reader state;
no native lifecycle or general rewind/restart contract is implied.

These lifecycle semantics are deliberately distinct. No common native
stream lifecycle API is introduced; future abstractions must be driven
by actual application requirements and explicit error/recovery contracts.

## Explicit native input binding in grafited

RingBufferInputSink is a generic prepared AudioInputSink for one
producer of a borrowed SPSC AudioRingBuffer. It validates channel/frame
metadata, rejects invalid blocks, and reports received, retained and
dropped frames plus overflow events and invalid blocks after producer
quiescence. It never waits for space or overwrites unread input.

The daemon's internal NativeInputBridge is separate from the graph:
native mono capture -> RingBufferInputSink -> AudioRingBuffer ->
RingBufferPlaybackProcessor -> RingBufferEngineProcessor -> mapped
session processor -> native stereo playback. It validates playback
metadata before consuming input and forwards render-batch hooks.
One playback owner advances the session; capture does not advance DSP
or inject events. FIFO storage and scratch are prepared before start.
The daemon reuses the bounded drift controller and diagnostic linear
SRC; see the [daemon guide](../GRAFITED_SESSION.md#opt-in-coreaudio-input-experimental)
for buffer and health policy. No new scheduling thread, graph cycle,
public session schema, or common native driver abstraction.
CoreAudio and ALSA are opt-in. The composite RuntimeSession driver
starts capture first and stops playback first, with RAII quiescence on
failure. Both backends borrow the bridge, which outlives them. ALSA
uses two independently negotiated PCM endpoints and the same logical
rate and mono input/stereo output policy. Only atomic delivered-frame
progress and transfer-finished flags are read during streaming;
combined diagnostics require both joins.

## Continuous ALSA processor playback

ALSA processor playback additionally accepts nullopt frame limit. Finite
counts remain positive with exact finite delivery/drain behavior.
Continuous mode reports requested_frames=0 and continuous=true after
stop; runs until cancellation or terminal error, retains pending PCM data
across partial writes, skips finite drain. stop joins after cancellation/drop.
The null PCM test is unpaced, not a real-time device. grafited rejects
literal ALSA "null" PCM in favor of its paced null backend.

## Continuous ALSA capture

AlsaCapture preserves its finite positive-count constructor and adds a
nullable frame limit. Finite mode still delivers exactly the requested
frames on healthy natural completion (including the last short block).
In continuous mode requested_frames=0 and continuous=true; the worker reads
up to its prepared block size until cancellation or a terminal error.
The sink receives exactly the returned complete frames in planar layout.
Successful delivery publishes a lock-free cumulative frame count;
transfer_finished becomes true at the end of the read phase, before
cleanup. It is false before start, and neither atomic substitutes for
join or permits reading the worker-owned full diagnostics. The one-shot
stop/cancel/join policy remains unchanged and drop discards unread PCM
data. Read errors, cleanup errors and recovered XRUNs are distinct.
Nonblocking polling and progress deadlines do not bound third-party
plugin calls. The daemon treats any capture/playback PCM XRUN as unhealthy
in the opt-in duplex path, even if recovery succeeded. The unpaced
ALSA null capture regression verifies transfer/lifecycle only; it is
not an audio device or a clock-quality test.

## Stream adaptation and offline I/O

CoreAudio and ALSA loopbacks use capture -> SPSC FIFO -> optional
adaptive SRC -> AudioProcessor -> playback. Capture and playback can
have different physical clocks. FIFO and resampler bridge drift outside
DSP; playback drives processing. AudioRingBuffer stores complete planar
frames, fixed capacity, one producer/consumer, no unread overwrite.
Buffer capacity/occupancy is not a measured latency. FIFO is not a
multi-reader history buffer. Linear multichannel SRC and drift adaptation
are available; actual tuning is configuration dependent. Offline
FileAudioBackend uses WavReader/WavWriter for PCM16 RIFF/WAVE and the
same processing interface, synchronous file I/O outside the RT contract.
No generalized async file streaming, seek, history buffer, multi-device
or transport timeline implemented. Keep device clock, monotonic DSP
frame timeline and media transport distinct.

## CoreMIDI

One explicitly selected source per instance, legacy MIDI 1.0 packet
block API. Enumerate source endpoint and display name on control side;
handles/indices are not persistent identity. Connect on construction,
stop terminally and destroy; new instance for another source. Setup
failure unwinds acquired resources. TimedMidiInput and queue/clock
must outlive stop; no other producer of that queue. Multiple instances
can share an ingress only via separate queues.

A lock-free one-shot admission gate accepts at most one callback at a
time; overlapping callbacks rejected and counted by list/packet, not
estimated messages. No locks, spin, allocation or logging in callback.
Shutdown closes admission, waits for admitted callback on control side,
disconnects/disposes port/client. Late callbacks cannot reach borrowed
adapter. Cleanup and closed/busy counters separate; no hard native
teardown time bound. Read producer stats after stop and consumer
stats after both threads stop. Recreate decoder for new stream.

Decode complete supported MIDI 1.0 short messages, multiple per packet,
interleaved realtime bytes; running status/split short messages not
supported. Skip SysEx, count orphan continuation bytes, malformed
statuses and truncation. Convert native Mach ticks relative to bracketed
steady-clock receipt observation using Mach timebase ratio. Zero or
unrepresentable times explicitly fall back to receipt. One snapshot
per packet; preserve original native time when representable, floor
valid regressive mapped frames at queue watermark (ordered submission).
Count native-time regressions between consecutive non-fallback packets
separately from accepted corrections and max adjustment. May compress
inter-event timing, not invent inter-message times; invalid/time-range
and full still reject, no watermark advance on rejection. No hardware
presentation timestamp equivalence or loss recovery.

## ALSA Sequencer MIDI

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
size. Strict timestamp submission is unchanged; CoreMIDI uses the native timestamp policy above. This is not
hardware
MIDI timestamp fidelity or physical sample accuracy. Count queue overrun,
invalid, foreign, unsupported and submit outcomes. Stop requests worker
termination, joins, then disconnects and closes; inspect stats only
after stop. No automatic reconnect or multiple producers of one queue.
The native monitor uses a software-paced Engine; audio integration uses the same
portable graph wiring. ALSA PCM behavior is independent of MIDI.

## Native processing time and shutdown

CoreAudio publishes a shared monotonic processing-entry anchor once per
valid nonzero render batch (native timestamp remains gap diagnostic).
ALSA renders a software block per process call; partial PCM writes do
not create new anchors. Start audio, observe clock, then attach MIDI;
stop native event producers before playback driver; inspect counters
only after appropriate quiescence. No device-independent latency
promise. Native synth examples share host/graph wiring and diagnostics;
lead is scheduling lookahead, not calibrated MIDI-to-audio latency.

## Guarantee boundary

| Guaranteed by the interface | Not guaranteed |
| --- | --- |
| Preallocated planar blocks and explicit lifetime | Unified start/stop semantics, hardware period or physical latency |
| Dedicated single producer per native adapter | Hotplug, reconnect, stable OS-independent identity |
| Explicit timestamp conversion or receipt fallback | MIDI 2.0, complete SysEx/running status, physical timing calibration |
| SPSC FIFO adaptation outside DSP | Multi-device synchronization or hard deadline on all hardware |
