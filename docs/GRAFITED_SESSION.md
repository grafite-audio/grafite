# Generic session hosting in grafited

For the versioned independent-client API, see [Control protocol v2](CONTROL_PROTOCOL.md).
The generic daemon supports only HTTP v2; standalone synth retains its separate API.

The required --session=FILE path is independent of the standalone synth. The daemon loads local trusted UTF-8 session definitions,
registers the built-in module contracts, constructs a fresh runtime
and manages the selected backend. It does not interpret instrument
recipes or frontend layouts. The polyphonic prototype is a separate executable, grafite_synth;
grafited requires --session.

## Command line

```sh
./build-release/grafited --backend=null \
    --session=examples/session/monophonic.session.json --seconds=1
```

Null supplies zero-filled logical input buses and discards all output
buses, including multiple buses and different channel widths. CoreAudio
and ALSA playback require one logical output bus. Any declared
logical inputs receive zero-filled samples from a prepared adapter by default;
the daemon reports native_input_mode=silence and
silent_input_invalid_blocks at stop. No physical input is opened.
A musical external-input enable does not activate a device. Native
capture requires a separate explicit binding (see below).
A stereo logical output works directly by default; other widths require
an explicit two-index native channel map (see below). The sample rate
and maximum block come from the session; ALSA
requires an integer sample rate. Device and native MIDI selection are
local CLI or host configuration policy, not portable session data. Synth-specific --midi, --demo, --voices, --reserve,
--gain, --instruments, --channel and --cc-map belong to grafite_synth
and are not accepted by grafited.

### Native output mapping

Use `--output-map=LEFT,RIGHT` to select the zero-based logical source
channel for each native stereo output channel. For example:

```sh
./build-release/grafited --backend=coreaudio --no-midi --listen=0 \
    --output-map=0,0 \
    --session=examples/instruments/subtractive/subtractive.session.json
```

The same mapping applies to ALSA. Indices must be 0..31 and within the
single logical bus width. Repetition duplicates samples; no sum, gain,
normalization or sample-rate conversion is performed. Without a map
only a stereo logical bus is accepted (unchanged direct path).
The map is rejected for null or multiple output buses.
Logical bus discovery, saved session, raw meter, protection and mute
remain upstream of mapping; physical channels do not change the
logical bus width. Invalid mapped blocks are counted after stop.
This is a fixed startup binding, not live routing or hardware latency
certification. Start at low playback volume.

### Opt-in CoreAudio input (experimental)

Only when native input is intentionally requested on a configured macOS
audio system:

```sh
./build-release/grafited --backend=coreaudio --no-midi --no-listen \
    --audio-input=external --output-map=0,0 \
    --session=examples/instruments/subtractive/subtractive.session.json
```

This opens the system default input device using the existing mono
CoreAudio client stream. It binds to the sole logical input bus, whose
ID must match exactly. Multiple buses, a wider input, an unknown ID or
null with capture requested are rejected; there is no GRAFITE
downmix, physical channel selection or fallback to silence.
OS authorization and native format acceptance remain prerequisites.
This is acquisition even if the instrument's external gain and enable
are zero. To avoid opening input, omit the option or explicitly use
`--no-audio-input` (including when overriding a host file).

Capture is a producer only. Playback owns the DSP timeline and reads
the prepared FIFO via the existing diagnostic linear SRC, unity gain
and bounded occupancy-based drift compensation (±300 ppm; proportional
0.1, smoothing time 0.25 s). Target frames are
max(4 × maximum block, ceil(0.05 × session sample rate)); capacity is
four times target. At 48 kHz / 512 this is 2400 / 9600 frames;
these values do not measure analog latency. Startup produces zeros until
primed. Excess capture frames are discarded rather than overwriting unread
samples. After starvation, zeros continue until re-primed; DSP and
events do not stop. Actual physical clocks, gain and signal quality
remain to be characterized; the SRC is not a band-limited converter.

Capture starts before playback and stops after playback; full diagnostics
are read after both stop. Capture render errors or two seconds of stalled
capture progress cause run failure. Invalid blocks, dropped capture frames,
post-start underflow, no consumed input, capture frame-accounting mismatch
or invalid native output callbacks make the completed run unhealthy, so
session save is not performed. Stop reports callback/frame counts,
render status, maximum callback gap, FIFO losses, recovery, pending/peak
occupancy and drift correction. Initial priming silence is not an
underflow. A healthy run is not proof of hardware deadlines or safe
acoustic levels. Physical checks remain deferred; do not activate capture
for numerical validation. An open microphone and loudspeaker can create
an acoustic feedback loop independent of the DSP graph.

### Opt-in ALSA input (experimental)

On Linux with ALSA compiled, the same logical input, mono capture and
FIFO policy apply. Select the input PCM independently of stereo output:

```sh
./build-release/grafited --backend=alsa --no-midi --no-listen \
    --audio-input=external --input-pcm=default --pcm=default --output-map=0,0 \
    --session=examples/instruments/subtractive/subtractive.session.json
```

This is a hardware example, not a software test command. The capture
PCM defaults independently to "default"; --pcm remains playback only.
--input-pcm requires both ALSA and an explicit logical input binding.
Host input_pcm is cleared together with audio_input by --no-audio-input;
explicit CLI --input-pcm and --no-audio-input conflict in either order.
Both native streams require the integer session rate to be accepted
exactly by the respective PCM endpoints. Requested period and buffer
sizes apply to both, but are negotiated separately. Applied sizes are
reported at startup. No automatic downmix or fallback to another PCM.
Literal ALSA "null" is rejected for both daemon directions because it
is unpaced; use the paced null backend for software-only runs.

Separate one-shot capture/playback workers stream continuously until
stop or terminal error. Capture starts first and joins after playback;
no new DSP owner or graph edge. Capture's delivered-frame progress and
both workers' transfer-completion flags are observed by the control
owner; early termination or two seconds of stalled capture progress
fail the run. Full diagnostics are only read after both join. The
existing capture worker delivers each completed read (including a partial
read), uses nonblocking PCM with bounded wait/progress policy, recovers
EPIPE when possible and treats suspend/disconnect/other errors as terminal.
Neither polling nor join establishes a hard bound on ALSA/plugin calls.
For this opt-in duplex path, any PCM XRUN in either direction is also
unhealthy even if recovered: PCM continuity may have been lost. The
existing playback-only XRUN policy remains unchanged. Stop reports
capture/delivery counts, partial reads, waits, errors and recovery,
playback counts/errors and shared FIFO diagnostics. Frame-accounting
mismatches, missing consumption, FIFO loss and invalid blocks are
unhealthy as in CoreAudio. Normal cancellation is not an error and
does not drain either continuous stream. As with other unhealthy
runs, do not overwrite a saved session. Device and hardware checks
remain deferred.

### Bounded null-backend diagnostic capture (experimental)

Use a fresh destination directory under an existing trusted local parent
and specify both options. The directory is created only after processing
stops; existing destinations are rejected, not overwritten.

```sh
mkdir -p develop/output/diagnostics
./build-release/grafited --backend=null --no-listen --no-midi --seconds=1 \
    --session=examples/session/multi_client.session.json \
    --capture-dir=develop/output/diagnostics/multi-client-baseline \
    --capture-frames=12000
```

The optional private processor decorator observes raw logical output buses
before output protection and host mute. It preallocates at most 16 MiB of
sample storage and captures a contiguous prefix from DSP frame zero. No
file I/O, allocation, locks or new threads are added to the processing
path. Capture capacity does not stop the daemon; when full, subsequent
samples are not retained. The capture is exported after driver stop/join.
A failed or interrupted run need not produce a capture. This is diagnostic
data, not a recording or streaming API.

The new directory contains samples.f32le (IEEE float32 little-endian,
frame-interleaved in declared output bus/channel order, no clipping or
nonfinite replacement) and capture.json (version 1, sample rate, bus
IDs/widths, first_frame, capacity_frames, captured_frames, processed_frames,
truncated and invalid_blocks). Reject invalid_blocks != 0, incomplete
measurement windows, unexpected byte lengths and nonfinite samples before
numerical interpretation. Truncated means processing advanced beyond the
requested capture capacity, not that retained frames were overwritten.
The format is experimental and is independent of the session and HTTP
contracts. A capture does not establish hardware or acoustic output.

The example declares the effect graph before the source graph and routes
the source's 80 Hz LFO through a source gain (0.25) to a downstream gain
(1.0). Both mono output buses expose the same signal at baseline; their
expected RMS over an integral number of periods is 0.25/sqrt(2).
The [independent multi-client demonstration](../examples/multi_client/README.md)
uses this fixture and verifies scheduled upstream/downstream gain changes
and graph persistence after one client exits. It is a raw DSP proof,
not an acoustic or hardware timing test.

### Event source binding

List compiled native MIDI sources, then bind a source index to a named
MIDI-only queue (the index is ephemeral and must be checked each launch):

```sh
./build-release/grafited --list-midi
unset GRAFITED_TOKEN
./build-release/grafited --backend=coreaudio \
    --session=examples/session/polyphonic.session.json \
    --midi-source=keyboard:0 --listen=8765
```

Use ALSA on Linux, or null for silent processing with native MIDI. Repeat
--midi-source=QUEUE:INDEX for distinct queues and distinct source indices.
The binding is exclusive: a sequenced HTTP v2 MIDI command to that
queue returns a retained rejected receipt (HTTP 200, native_midi_owned).
Other queues remain under the serialized service owner. Unknown, unclassified,
parameter-only and mixed queues cannot use the exclusive binding.
Mixed queues remain usable by the virtual service. For explicit shared
ownership use --merge-midi-source=QUEUE:INDEX instead. It retains the
service queue and adds a dedicated SPSC queue per native source. Repeat
for different indices on the same input. It accepts MIDI-capable mixed
queues, with the HTTP MIDI and parameter adapters serialized on the
primary service queue. Exclusive and merged bindings cannot coexist on
one input. A native index may only occur once in the entire plan.

The primary queue precedes native queues in ascending source index for
identical absolute frames. A block snapshots each source independently,
then consumes due events in absolute frame order. Late events are clamped
to offset zero but retain original ordering. Future events are retained;
excess due events are dropped and counted per source. Per-input limit is
eight queues including the primary, 16384 total slots per merged input
and 131072 slots in the complete daemon plan, including added queues.
There is no implicit fan-out, live rebinding or hotplug reconnect.
CoreMIDI preserves the native timestamp mapping; ALSA uses monotonic
receipt time, as in the existing native adapters. Both map to the audio processing
clock and each owns its bounded SPSC queue. Native input starts after clock publication
and stops before audio; pending events at shutdown need not be delivered.
Native timing/overflow and cleanup diagnostics are reported after stop.

Add --save-session=FILE to save a new definition with applied scalar
targets after clean stop. The source is not modified unless explicitly
used as destination. Saving is skipped on unhealthy DSP/transport,
and file errors fail the process without in-place truncation. Pending
events and transient DSP state are not saved. Capture must fit the
startup event capacity; if not, validation fails and the old file
is preserved. --state optionally prints the processing frame.

The daemon applies initial policy limits: sample rate 8–192 kHz,
block 16–4096, max events per port 1–4096, up to 32 graphs, 256
modules, 256 declared boundary ports, 32 input and 32 output buses,
32 channels per module/boundary, 2048 graph links/exposures, 256
domain routes in total (instantaneous plus explicitly delayed), 128 queues
(16384 entries each; 131072 total) and
2048 initial targets. The domain also enforces its delayed-route sample
storage limit; see [session format](SESSION_FORMAT.md#delayed-domain-audio-connections).
These are not a complete untrusted-factory
sandbox or memory/CPU budget. Only trusted local input is supported.

## Local HTTP v2

```sh
unset GRAFITED_TOKEN
./build-release/grafited --backend=coreaudio \
    --session=examples/session/monophonic.session.json \
    --save-session=/tmp/monophonic-saved.session.json --listen=8765
```

On Linux select --backend=alsa (and optionally --pcm=NAME). For silent
tests select null. With no explicit GRAFITED_TOKEN, sessionctl.py discovers
and authenticates automatically from another terminal. The generic service
does not provide a synth WebUI. The only generic control interface is
HTTP v2, with loopback-only bearer authentication, Host/Origin checks,
bounded JSON bodies and generation-bound reads. See
[CONTROL_PROTOCOL](CONTROL_PROTOCOL.md) and its OpenAPI schema for
the exact endpoint, request and receipt contracts.

Keys are case-sensitive symbolic IDs. 202 indicates admission, not
applied state. Commands use an explicit generation, registered stream
and sequence; both ordered arrival and strict absolute-frame
scheduling are supported. Requested targets change only on admission.
Queue discovery reports midi and parameter capabilities, kind, source,
native_indices, midi_writable and cancel_supported. Native-owned
queues reject service MIDI; merged inputs remain writable. Complete
short MIDI messages only, no SysEx or running status. No global Panic,
HTTP file load/save, live graph replacement, remote access or dynamic
plugin loading. Paged discovery uses a 60 KiB JSON budget.

For manual mode, generate a random token in the server terminal and
set the same value in the client terminal. Do not mix automatic
discovery and explicit credentials. Keep playback gain low initially.

```sh
export GRAFITED_TOKEN="$(openssl rand -hex 32)"
./build-release/grafited --backend=null --listen=8765 \
    --session=examples/session/monophonic.session.json
```

A direct capability read requires only the bearer; subsequent reads
include the advertised generation. Use sessionctl for full command
envelopes and stream registration.

```sh
curl -fsS -H "Authorization: Bearer $GRAFITED_TOKEN" \
    http://127.0.0.1:8765/v2/capabilities
```

The monophonic and polyphonic examples are entirely declarative.
The full standalone prototype runs in the independent grafite_synth
application, with its existing native MIDI, overlap, state publication,
emergency control and frontend behavior. Generic daemon-backed
declarative polyphony is available. Independent orchestrated
applications use the independent client SDKs; the standalone
synth is not required to implement a second mode. See
[extension architecture](architecture/extensions.md).

## Independent Python client

The example sessionctl.py launcher and installed grafite-sessionctl
use the independent Python SDK, which uses only the standard library
and the public local HTTP protocol. No DSP/session build or link is
needed. The SDK negotiates v2, discovers instances, enumerates pages
and the CLI uses a one-shot command stream. See the [client guide](guides/client.md)
and [Python API](api/client-python.md) / [C++ API](api/client-cpp.md).
CLI list commands
return pages with their own snapshot metadata; mutations print receipts
and return nonzero for rejected/indeterminate outcomes. No blind retry
on uncertain submission. Shutdown is generation-bound.

```sh
python3 examples/session/sessionctl.py --port 8765 graphs
python3 examples/session/sessionctl.py --port 8765 parameters voice
python3 examples/session/sessionctl.py --port 8765 set voice level gain 0.02
python3 examples/session/sessionctl.py --port 8765 midi keyboard 144 69 100
python3 examples/session/sessionctl.py --port 8765 midi keyboard 128 69 0
python3 examples/session/sessionctl.py --port 8765 shutdown
```

With automatic discovery, omit --port for a unique instance. With an
explicit GRAFITED_TOKEN, set the same value in the client environment
and use the explicit port (legacy default 8765).
The generic daemon serves no credential-free routes or embedded UI.

## Shared source example

With native index 0 confirmed by --list-midi, start the polyphonic
session with --merge-midi-source=keyboard:0 instead of --midi-source.
The service remains MIDI writable; use sessionctl with automatic discovery
or with the same explicit bearer
credential to play/release a different note while the physical device
plays. Additional distinct native indices may bind to the same ingress.
No per-source note ownership or automatic lost-message recovery. Keep
volume low. See local discovery below.

## Host output mute

Submit a sequenced mute command with muted=true or false. A successful
receipt includes an operation request_id. GET /v2/status with generation
includes host_mute: requested_muted, completed_muted, pending, request_id,
completed_id. A matching completed_id
with pending=false acknowledges the latest target at the end of a
software processing block, not device playback. The block in which
attenuation finishes may contain nonzero ramp samples before reaching
zero; subsequent valid blocks are fully silent until unmute is observed.
completed_muted is the last completed target, not instantaneous transition gain. Repeat
requests for the same target reuse the request ID; a newer opposing
request supersedes the earlier one. IDs are local to the service run.

Mute attenuates every logical output bus to exact zero over 5 ms
(rounded up to a sample), then remains latched; unmute ramps back.
The DSP, processing clock, note/control events, parameter state and
upstream raw metering continue. Unmute can restore already sounding
notes. It is not Panic, reset, event cancellation or an acoustic
safety guarantee. The mute is always active as a capability, even
with --output-protection=off. Mute is independent of scoped module Panic.
Existing audio in device buffers is not cancelled. A new service
instance starts unmuted; mute is not persisted in session JSON.

```sh
python3 examples/session/sessionctl.py mute
python3 examples/session/sessionctl.py status
python3 examples/session/sessionctl.py unmute
```

## Scoped emergency operations

GET /v2/graphs/GRAPH/modules advertises panic_supported per prepared
top-level module. GET /v2/queues includes cancel_supported (MIDI-only,
including native-exclusive and merged inputs). Submit panic or cancel
through /v2/commands. A successful operation receipt returns request_id.
Generation-bound GET on the scoped /panic or /cancel state route returns
request_id, completed_id, pending, batches and discarded_events
(cumulative, zero for module Panic). Unknown resources and unsupported
operations are retained domain rejections for commands; corresponding
state reads return 404 or 409. Request IDs are scoped
to one operation/resource/run. Requests captured together may coalesce;
completion of a newer ID covers earlier IDs, not individual executions.
Completion acknowledges the end of the DSP block, not device playback.

Panic terminates the addressed module's sound and clears its sustain
where defined, preserving scalar targets. Initially only prepared
PolyphonicVoiceNode opts in, including declarative polyphony. It is not
inferred from MIDI, reset or composite membership; downstream tails
and other graphs may still sound. It does not discard queued events.

Cancel discards each selected queue's independently captured published
prefix, including future events, on the processing owner before ingress.
For merged inputs this covers the primary plus all native queues.
It preserves each producer's accepted frame watermark and ordinary
drop/delivery statistics. No mixed, parameter-only or unclassified
queue cancellation. Later publications may survive and be delivered in
the same block. It does not stop devices, terminate active notes or
cancel other queues. The block processes cancellation before Panic
for captured requests, then normal DSP. No atomic cross-resource
transaction, note ownership or admission freeze; use host mute if
universal output silence is required.

## Applied parameter snapshots

GET /v2/graphs/GRAPH/parameters returns paged descriptor, requested,
writable and applied fields. Each page additionally returns
applied_sequence (zero until first publication), applied_frame_end
(exclusive processing frame, null before publication), and applied for
each exposed scalar. Applied is a validated receiver target or null
when unavailable; it is neither a guessed default nor the current
smoothed sample value. Unbound exposed parameters can still be read
when the receiver supports inspection. The daemon limits expanded
exposed targets to 2048 at startup.

The first successful nonzero block publishes a snapshot, then the
first block ending at least ceil(0.05 * sample_rate) frames after the
previous publication (nominal maximum 20 Hz after the first snapshot,
not a wall-clock timer). One publication contains all exposed targets
from the same completed DSP block. Each HTTP response reads one
snapshot; separate graph requests can observe different sequences.
Requested fields are current control-owner values and do not belong
to that snapshot. Intermediate snapshots may be skipped. Requested
and applied equality is not a per-command acknowledgement. Mute does
not pause state publication. No processing-side network work or live
control-side DSP reads. Session saving still captures stopped targets
directly rather than using a potentially older published snapshot.

## Automatic local discovery (POSIX)

For a normal local run, do not export GRAFITED_TOKEN. Start the service
with --listen=0 to allocate a loopback port automatically, or choose a
fixed port. In another terminal:

```sh
python3 examples/session/sessionctl.py status
python3 examples/session/sessionctl.py parameters voice
python3 examples/session/sessionctl.py mute
python3 examples/session/sessionctl.py unmute
python3 examples/session/sessionctl.py instances
python3 examples/session/sessionctl.py shutdown
```

With multiple grafited instances, select --port PORT or --instance ID
from instances; no arbitrary default selection. Use --service grafite_synth
for common standalone status/instances/shutdown operations. Listings
never print tokens. Explicit GRAFITED_TOKEN (32..128 URL-safe characters)
retains manual mode with no descriptor, including automation; an empty
or invalid explicit token is rejected. Unset the variable in both shells
to return to automatic mode.

Discovery records are private transient files under /tmp/grafite-UID,
or an absolute GRAFITE_RUNTIME_DIR in a trusted parent shared by client
and service. Directory mode 0700 and file mode 0600, both owned by the
effective user; unsafe permissions and final symlinks are rejected.
Per-instance records contain a random 256-bit bearer, random instance
ID, PID and actual port. An exclusive advisory file lock is held for
listener lifetime. Publication uses a complete locked inode and an
atomic non-replacing link; removal precedes unlocking. After a crash,
unlocked records are ignored (including PID reuse); they are not
automatically deleted. This avoids destructive stale-file cleanup
races. No durability or atomic connection/liveness guarantee is
claimed. Restart creates a new credential. Failed/stopped listeners
cannot be discovered normally. POSIX local filesystem only, same-UID
trust model, not process isolation. No secret in routine output,
command arguments or session configuration. Keep existing HTTP
authentication and exact Host/Origin checks. See
[service contracts](architecture/services-and-applications.md).

## Machine-local host configuration

Use an explicit --host=FILE for either executable. No implicit file
search, auto-save or change to portable session JSON. The shared
experimental grafite.host v1 file is a strict UTF-8 JSON object
(maximum 64 KiB, regular file, trusted local parent). Unknown members,
duplicate JSON keys, unsupported versions and incompatible final
backend options reject. No credentials, session paths, DSP settings
or transient runtime data are accepted. For example:

```sh
./build-release/grafited --host=examples/session/null.host.json \
    --session=examples/session/polyphonic.session.json
```

Fields: format and version required; backend, listen (port 0..65535
or null), output_protection (boolean), pcm (ALSA PCM name),
period_frames (16..16384), buffer_frames (32..262144) optional.
ALSA buffer must exceed period; defaults are DSP block and four
periods. These are requested ALSA sizes, not physical latency.
CoreAudio uses the system default stereo output and native buffer
policy; no false device selection guarantee. DSP sample rate and
maximum block remain session properties.

The daemon additionally accepts output_map (two integer channel indices,
CLI --output-map overrides the entire array), audio_input (nonempty
logical mono input ID, native backend only; CLI --audio-input=BUS
overrides it), input_pcm (optional ALSA capture PCM name, CLI
--input-pcm=NAME overrides it; --no-audio-input clears both fields),
and midi_bindings, an array of
{queue, mode, source}, with mode exclusive or merged. The standalone
synth instead accepts one midi selector. Each selector contains
exactly one of uid (nonzero signed CoreMIDI unique ID), name (exact
display name), index (ephemeral nonnegative integer). Prefer UID
when available; otherwise deliberately choose an unambiguous name,
or an explicit index. No automatic fallback on missing/ambiguous
identity. CoreMIDI --list-midi prints uid when available; ALSA
Sequencer addresses are not persistent IDs. The daemon resolves
configured selectors once against one enumeration and uses those
same native handles for startup, with existing queue ownership checks.
No automatic reconnect or guarantee against concurrent hardware
removal. Example macOS daemon host file:

```json
{
  "format": "grafite.host",
  "version": 1,
  "backend": "coreaudio",
  "listen": 0,
  "midi_bindings": [
    {"queue": "keyboard", "mode": "merged",
     "source": {"name": "MIDI KEYBOARD"}}
  ]
}
```

Precedence: built-in defaults, explicit host file, CLI overrides
(regardless of --host argument position). --no-listen disables the
configured listener. Any CLI --midi-source/--merge-midi-source
replaces the whole host MIDI plan; --no-midi clears it. For standalone,
--midi=INDEX overrides its configured selector. Conflicting explicit
disable/enable flags reject, including audio input. Backend changes
do not silently discard
ALSA-only fields; use an appropriate host file. Session topology,
parameter state, duration and application-specific synth controls
remain outside this format.

## Optional Corda instrument

Use a trusted checkout of grafite-audio/grafite-corda (C11 or later)
with simdjson and OpenSSL Crypto installed. Only grafited needs the
provider. The default build has no Corda dependency or bank option.

```sh
cmake -S . -B develop/output/corda -DCMAKE_BUILD_TYPE=Release \
    -DGRAFITE_CORDA_SOURCE="$PWD/../grafite-corda"
cmake --build develop/output/corda --target grafited --parallel 4
develop/output/corda/grafited --session=warm.json --corda-bank=warm.gbk \
    --backend=null --no-midi --no-listen --seconds=1
```

Generate both files with the Corda lab and corda_session as described in
[Corda C11](https://github.com/grafite-audio/grafite-corda/blob/develop/docs/C11.md).
Repeat --corda-bank for distinct trusted local assets. The daemon registers
corda.instrument 1.0 before parsing a session only when banks are supplied.
Sessions reference manifest IDs. The daemon neither searches for files
nor accepts bank paths over HTTP. Stop and restart to change bindings.
Do not use a bank as a save destination.

For a direct MIDI-only input feeding Corda, a failed native submission
of a valid message triggers recovery at the next valid positive block.
The consumer discards the affected native queue prefix and silences the
connected Corda module, including voices from other sources. Drain drops
also trigger recovery on the next block. Service queues keep pending
events. Other modules sharing a discarded native queue also lose that
prefix. Producer watermarks do not rewind. Recovery is counted as
midi_recoveries at shutdown and prevents saving. This does not detect
loss upstream of the adapter or follow indirect graph routing.

HTTP rejection does not revoke earlier admissions. On a lost release,
stop sending notes, cancel the queue and wait for completion, then panic
the module and wait again. Resume after the scheduling watermark. See
[Control protocol](CONTROL_PROTOCOL.md) for generation and stream rules.
