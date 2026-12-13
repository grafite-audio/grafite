# Generic session hosting in grafited

For the versioned independent-client API, see [Control protocol v2](CONTROL_PROTOCOL.md).
The v1 examples below remain supported.

The required --session=FILE path is independent of the standalone synth. The daemon loads local trusted UTF-8 session definitions,
registers the nine built-in module contracts, constructs a fresh runtime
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
and ALSA playback require no input buses and exactly one stereo output
bus. The sample rate and maximum block come from the session; ALSA
requires an integer sample rate. Device and native MIDI selection are
local CLI or host configuration policy, not portable session data. Synth-specific --midi, --demo, --voices, --reserve,
--gain, --instruments, --channel and --cc-map belong to grafite_synth
and are not accepted by grafited.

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
The binding is exclusive: HTTP MIDI to that queue returns 409. Other
queues remain under the serialized service owner. Unknown, unclassified,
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
intergraph routes, 128 queues (16384 entries each; 131072 total) and
2048 initial targets. These are not a complete untrusted-factory
sandbox or memory/CPU budget. Only trusted local input is supported.

## Local HTTP v1

```sh
unset GRAFITED_TOKEN
./build-release/grafited --backend=coreaudio \
    --session=examples/session/monophonic.session.json \
    --save-session=/tmp/monophonic-saved.session.json --listen=8765
```

On Linux select --backend=alsa (and optionally --pcm=NAME). For silent
tests select null. With no explicit GRAFITED_TOKEN, sessionctl.py discovers
and authenticates automatically from another terminal. The generic service
does not provide a synth WebUI. Routes use the
same loopback-only bearer authentication, Host/Origin checks, empty
request body and response limits as the existing transport.

| Method | Path | Purpose |
| --- | --- | --- |
| GET | /v1/status | Session mode, backend, clock frame, graph count, transport counters |
| GET | /v1/session | Session identity and ordered logical audio buses |
| GET | /v1/graphs | Graph identities/labels |
| GET | /v1/graphs/GRAPH/modules | Module IDs and explicit panic_supported |
| GET/POST | /v1/graphs/GRAPH/modules/MODULE/panic | Inspect/request supported module Panic |
| GET/POST | /v1/queues/QUEUE/cancel | Inspect/request MIDI-only ingress cancellation |
| GET | /v1/queues | Bound event queues, capacity, graph/input, control kind |
| GET | /v1/graphs/GRAPH/parameters | Descriptor metadata, requested and applied targets, writable flag, snapshot frame |
| POST | /v1/graphs/GRAPH/parameters/INPUT/KEY?value=VALUE | Queue parameter update |
| POST | /v1/queues/QUEUE/midi?bytes=144,69,100 | Queue raw MIDI short message |
| POST | /v1/mute | Request latched host output mute |
| POST | /v1/unmute | Request explicit host output restoration |
| POST | /v1/shutdown | Stop and save if requested |

Keys are the existing case-sensitive ASCII symbolic IDs. 202 indicates
queued, not applied. Timing uses the shared processing clock with
three-block lead and explicit arrival-order correction. Rejected
commands do not change requested targets. Requested values start from
constructor defaults/initial overrides, and never claim to be a live
DSP snapshot. The service owner submits only into its primary queues;
each native binding has its own exclusive producer.
Queue discovery includes capabilities (midi and parameter booleans)
resolved from the actual receiver contracts and graph boundaries.
The retained kind values parameter and raw_midi describe exclusive
support; mixed means both, and unclassified means neither. A queue
without exposed parameters is not automatically MIDI-capable.
Only advertised operations are accepted; unknown or non-MIDI queues
return 404 for MIDI writes. MIDI indicates short MIDI 1.0 family
support, not support for every message. Discovery also includes source
(kind service, native_midi with index, merged with sorted indices, or
none) and midi_writable. Merged inputs remain HTTP MIDI writable. A
native-owned queue retains MIDI capability but rejects HTTP MIDI with
409. HTTP accepts complete short messages, not SysEx or running status.
No global Panic endpoint; for the
example, CC120 reaches the MIDI controller's kill output and ADSR.
A generic client must know its receiver semantics. There is no HTTP
file load/save, live graph replacement, public remote access or dynamic
plugin loading. Large discovery responses remain subject to the 64 KiB encoded HTTP
response limit (including headers), checked after serialization. The
request cap is 8 KiB and the target cap 512 bytes. The current service
schedules on arrival, not a client-specified absolute frame. See
[ADR 0006](decisions/0006-extension-boundaries.md) for the planned
control contract; it is not part of the current v1 API.

Manual HTTP requests below require starting a separate manual-mode
listener (stop any existing instance on port 8765 first). Generate an
explicit random token in the server terminal and set the same value in
the client terminal. Do not mix the automatic-mode launch above with
these manual credentials. Keep playback gain low initially.

```sh
export GRAFITED_TOKEN="$(openssl rand -hex 32)"
./build-release/grafited --backend=null --listen=8765 \
    --session=examples/session/monophonic.session.json
```

```sh
BASE=http://127.0.0.1:8765/v1
curl -fsS -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/graphs"
curl -fsS -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/graphs/voice/parameters"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" \
    "$BASE/queues/keyboard/midi?bytes=144,69,100"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" \
    "$BASE/graphs/voice/parameters/level/gain?value=0.02"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" \
    "$BASE/queues/keyboard/midi?bytes=128,69,0"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" \
    "$BASE/shutdown"
```

The monophonic and polyphonic examples are entirely declarative.
The full standalone prototype runs in the independent grafite_synth
application, with its existing native MIDI, overlap, state publication,
emergency control and frontend behavior. Generic daemon-backed
declarative polyphony is available. Independent orchestrated
applications may use the future client SDK; the standalone
synth is not required to implement a second mode. See
[extension architecture](architecture/extensions.md).

## Independent Python client

The example sessionctl.py and its local_discovery.py helper use only
Python's standard library and the public local HTTP protocol. They do
not import or link GRAFITE.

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

Authenticated POST /v1/mute and /v1/unmute return 202 with queued and
request_id. GET /v1/status includes host_mute: supported, requested_muted,
completed_muted, pending, request_id, completed_id. A matching completed_id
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
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/mute"
curl -fsS -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/status"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/unmute"
```

## Scoped emergency operations

GET /v1/graphs/GRAPH/modules advertises panic_supported per prepared
top-level module. GET /v1/queues adds cancel_supported (MIDI-only,
including native-exclusive and merged inputs). Authenticated POST to
a supported /panic or /cancel route returns 202 and request_id; GET
the same route for supported, request_id, completed_id, pending,
batches and discarded_events (cumulative, zero for module Panic).
Unknown resources return 404; known unsupported resources return 409.
No query or body is accepted for these routes. Request IDs are scoped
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

GET /v1/graphs/GRAPH/parameters retains target_kind=requested and all
existing descriptor/requested/writable fields. It additionally returns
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

The daemon additionally accepts midi_bindings, an array of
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
disable/enable flags reject. Backend changes do not silently discard
ALSA-only fields; use an appropriate host file. Session topology,
parameter state, duration and application-specific synth controls
remain outside this format.
