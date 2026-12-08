# Standalone synth guide

grafite_synth owns the portable processing engine in-process, without
grafited. See [service contracts](../architecture/services-and-applications.md)
for guarantees, [native validation](native-validation.md) for synthesis
examples, and [development](../DEVELOPMENT.md) for full regression.

## Standalone synth service

The optional --host=FILE accepts the shared machine-local configuration
described in the [host guide](../GRAFITED_SESSION.md#machine-local-host-configuration).
For example, --host=examples/session/null.host.json starts paced null
processing with automatic HTTP discovery. For native MIDI, use a
standalone host field such as "midi": {"name": "MIDI KEYBOARD"} with
the appropriate backend, or a CoreMIDI UID from --list-midi. Use
--midi=INDEX to override the selector, --no-midi to clear it and
--no-listen to disable the listener. Synth-specific controls remain CLI
options, not persistent host policy.

Build with GRAFITE_BUILD_SYNTH=ON (default); native backends
remain optional. grafite_synth --help lists the compiled backends.
No hardware required for these checks:

```sh
./build-release/grafite_synth --self-test
./build-release/grafite_synth --backend=null --seconds=2 --demo --state
./build-release/grafite_synth --backend=null --state
```

The last command runs until Ctrl-C or SIGTERM. Confirm readiness,
advancing frame/sequence, and clean stopped diagnostics. No audio
is heard in null mode. Self-test checks exactly 48000 frames,
4 MIDI deliveries, 2 parameter deliveries, finite nonzero audio,
updated targets, final silence and idle voices. Live duration
counts from readiness, not from frame zero; the demo is queued
before startup and plays once (notes end at frame 24000).
An arbitrary interruption does not promise final idle voices.

macOS native validation, at low speaker volume:

```sh
./build-release/grafite_synth --backend=coreaudio --seconds=2 --demo --state
./build-release/grafite_synth --list-midi --backend=coreaudio
./build-release/grafite_synth --backend=coreaudio --midi=0 --state --cc-map
```

Choose the actual source index from enumeration. Play notes and
release keys; Ctrl-C to stop. Repeat startup/shutdown. No external
MIDI required for demo. ALSA equivalents use --backend=alsa
and optional --pcm=NAME. Do not select ALSA null for live service;
use explicit --backend=null. Linux continuous mode is exercised
by the alsa_playback CTest against the null PCM. Native device
selection, XRUN and MIDI diagnostics are not a full hardware test.

## Local HTTP control v1

The native CLI client now supports automatic discovery for both services.
For standalone status and shutdown without copying a token, unset
GRAFITED_TOKEN, launch with --listen=0, and use
`python3 examples/session/sessionctl.py --service grafite_synth status`
or the shutdown command. See [local discovery](../GRAFITED_SESSION.md#automatic-local-discovery-posix).
Browser authentication still uses the manual token workflow below;
a separate secure browser bootstrap is planned.

For explicit manual HTTP mode, run with a random token in the environment:
```sh
export GRAFITED_TOKEN=$(openssl rand -hex 32)
./build-release/grafite_synth --backend=null --listen=8765 --state
```

In another terminal set the same token (shell exports do not
propagate to existing unrelated shells). Use exactly the IPv4
loopback host; no cross-origin requests or credential in URLs.
```sh
BASE=http://127.0.0.1:8765/v1
curl -fsS -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/status"
curl -fsS -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/1/parameters"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/1/parameters/10?value=2500"
curl -fsS -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/1/state"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/1/notes/60?velocity=100"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/1/notes/60?velocity=0"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/1/panic"
curl -fsS -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/1/state"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/panic"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/shutdown"
```
202 means queued, not applied. Poll state after scheduling lead.
Use native backend for audio. With --midi=INDEX, virtual notes
return 409 but parameter control and emergency Panic work. Demo
rejects virtual notes and parameter writes, not emergency Panic.
Scoped POST /v1/instruments/ID/panic and global POST /v1/panic
return 202 for a pending emergency request, not a MIDI queue entry.
Poll the instrument state or global status until panic_pending is false.
The browser waits for acknowledgement. New virtual note writes return
409 panic_pending while the resource is pending/in-flight. Physical
MIDI remains active; release and replay keys after panic. Pending MIDI
published before the cancellation boundary is discarded, parameters
are not cancelled. No hard DAC silence latency is guaranteed.

For native acceptance, select the actual device index, start at low
gain and keep the MIDI keyboard connected. Use two instruments:
```sh
./build-release/grafite_synth --backend=coreaudio --midi=0 \
    --instruments=2 --listen=8765 --gain=0.05 --state
```
Hold physical notes and a sustain pedal if available. Trigger scoped
Panic for instrument 1 and confirm silence, no tails and sustain off;
release/replay and confirm new notes sound. Verify instrument 2 is
unaffected. Then sound both instruments and trigger global Panic.
Check both resources' panic counters, state and continued frame
progress; stop and inspect separate panic/transport diagnostics.
Use the equivalent ALSA backend and enumerated source on Linux.
`ctest --test-dir build -R '^grafited_panic covers full queues, scoped/global
cancellation, output samples and concurrent producer/control/processing
without hardware. It is included in targeted TSan.
Do not expose the prototype via forwarding or a reverse proxy.
Do not commit the credential.

Automated integration (ephemeral port, random token):
```sh
python3 tests/runtime/grafited_http.py ./build-release/grafite_synth
```
CTest grafited_local_http is registered when Python3 is available.
The UNIX CTest local_http_resilience uses a controlled monotonic clock
and injected accept/configure errors with loopback peers. Run both in
Debug and Release. Admission remains bounded, header timeout is 250 ms
and the response deadline is one second from response preparation.
An empty peer at least 50 ms old may be replaced by an admitted peer
under saturation; no hard request latency is guaranteed. Live control
failure disables HTTP and leaves processing active until normal stop;
inspect the separate http_degraded and transport counters at shutdown.
Checks separate connections, auth, Host/Origin, schema, state,
parameter validation, note lifecycle, panic, ownership conflicts,
slow-peer isolation across slots, fragmented request completion, header
limit, absolute deadline and shutdown with incomplete peers. See the [transport contract](../architecture/services-and-applications.md).
The daemon builds without the examples include directory; shared internal
recipes are in apps/common/synthesis. For standalone-only build use GRAFITE_BUILD_EXAMPLES=OFF,
GRAFITE_BUILD_DAEMON=OFF and GRAFITE_BUILD_SYNTH=ON.

## First web frontend

Build grafite_synth normally; HTML/CSS/JS are embedded during CMake
configuration and rebuilt when changed. No npm, Node.js or
additional service required at runtime.

```sh
export GRAFITED_TOKEN=$(openssl rand -hex 32)
echo "$GRAFITED_TOKEN"
./build-release/grafite_synth --backend=coreaudio --listen=8765 --voices=16 --reserve=4
```

Open http://127.0.0.1:8765/ in a browser and enter the token.
Use the exact host, not localhost. Null backend permits silent
UI tests. ALSA uses --backend=alsa. With --midi=INDEX, physical
MIDI owns notes while UI parameters remain writable. With
--demo the UI permits Panic but no note or parameter writes. Verify
sliders (including ends),
live voice counts, mouse/touch and computer key note release,
including Z S X D C V G B H N J M (C4–B4) and
Q 2 W 3 E R 5 T 6 Y 7 U I (C5–C6). The physical QWERTY
positions are used (not character case or shifted characters).
Check chords, key repeat, blur, focus on text/range controls and
disabled but visible physical-MIDI monitoring. White keys must
retain equal width; black keys are opaque and centered at seams.
On narrow displays scroll the keyboard horizontally. Also check
pointer cancellation, all sound off, and reconnection after
stopping/restarting the service. Close the page only after
releasing virtual notes; if a connection is interrupted, reconnect
and use All sound off if needed. Multiple browser tabs share
the same virtual source; no independent note ownership.
Observe native stopped diagnostics after Ctrl-C. Never expose
this prototype to other hosts. See the [browser contract](../architecture/services-and-applications.md).

Run the existing HTTP integration script for asset/route/security
regression. Actual browser rendering and interactive usability
are manual checks; they are not covered by the Python test.

### Restart and MIDI troubleshooting

If --listen=8765 fails with Address already in use, inspect
`lsof -nP -iTCP:8765 -sTCP:LISTEN` and `pgrep -fl grafite_synth`.
Closing the browser does not stop the standalone service; Ctrl-C or the
authenticated shutdown endpoint does. SO_REUSEADDR enables
normal immediate restart once the old listener is gone; a
second live listener is rejected. Choose --listen=0 for an
OS-assigned port if desired (ready output reports the port).

When a physical keyboard produces no sound, check selected
midi_source_name and endpoint/address at startup, use --state,
then Ctrl-C and inspect stopped diagnostics. CoreMIDI callbacks,
packets, messages, accepted and delivered distinguish missing
input from parser/timestamp/queue rejection. ALSA received,
accepted and delivered provide analogous evidence. No activity
alone is not a failure; healthy=1 does not prove a connected
or transmitting keyboard. Test --demo or the native MIDI
example independently before changing DSP or backend code.

The HTTP test restarts on the same assigned port and checks
that concurrent listeners fail.

### Fixed multigraph hosting

```sh
./build-release/grafite_synth --self-test-multigraph
./build-release/grafite_synth --backend=coreaudio --listen=8765 --instruments=2 --voices=8 --reserve=2 --state
```

Set GRAFITED_TOKEN as for the single instrument. The first command
is deterministic/offline, requires no audio hardware or listener.
The second creates two independent instruments and one stereo
mixer graph (1/2 normalization). Use the existing authenticated
curl helpers (gget/gpost in manual testing, or curl with bearer
header) to access /v1/instruments/1 and /v1/instruments/2.
For example (BASE=http://127.0.0.1:8765/v1):

```sh
curl -fsS -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/1/notes/60?velocity=100"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/2/notes/67?velocity=100"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/2/parameters/10?value=500"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/2/panic"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/1/notes/60?velocity=0"
```

With --midi=INDEX, instrument 1 is physical MIDI only and
instrument 2 accepts virtual notes; both accept parameter writes.
The browser selector can switch among the fixed instrument registry. --instruments=1
retains the original signal path. No clipping guarantee; keep
gain conservative. Do not combine N>1 with --demo or omit --listen.
The integration script covers null-backend multigraph isolation,
and CTest runs the deterministic mixer self-test.

## Shared instrument parameters

See the [native guide](native-validation.md) and [DSP contract](../architecture/dsp.md).
The standalone synth has independent MIDI and parameter queues; patch targets
and smoothed values are distinct. Explicit reset restores defaults, MIDI
CC120/121/123 preserve the patch. Use published state, not concurrent live
DSP reads. The browser handles resource selection and coalesced parameter
updates; no generic note ownership across clients.
 --output-on-failure` covers full queues, scoped/global
cancellation, output samples and concurrent producer/control/processing
without hardware. It is included in targeted TSan.
Do not expose the prototype via forwarding or a reverse proxy.
Do not commit the credential.

Automated integration (ephemeral port, random token):
```sh
python3 tests/runtime/grafited_http.py ./build-release/grafite_synth
```
CTest grafited_local_http is registered when Python3 is available.
The UNIX CTest local_http_resilience uses a controlled monotonic clock
and injected accept/configure errors with loopback peers. Run both in
Debug and Release. Admission remains bounded, header timeout is 250 ms
and the response deadline is one second from response preparation.
An empty peer at least 50 ms old may be replaced by an admitted peer
under saturation; no hard request latency is guaranteed. Live control
failure disables HTTP and leaves processing active until normal stop;
inspect the separate http_degraded and transport counters at shutdown.
Checks separate connections, auth, Host/Origin, schema, state,
parameter validation, note lifecycle, panic, ownership conflicts,
slow-peer isolation across slots, fragmented request completion, header
limit, absolute deadline and shutdown with incomplete peers. See the [transport contract](../architecture/services-and-applications.md).
The daemon builds without the examples include directory; shared internal
recipes are in apps/common/synthesis. For standalone-only build use GRAFITE_BUILD_EXAMPLES=OFF,
GRAFITE_BUILD_DAEMON=OFF and GRAFITE_BUILD_SYNTH=ON.

## First web frontend

Build grafite_synth normally; HTML/CSS/JS are embedded during CMake
configuration and rebuilt when changed. No npm, Node.js or
additional service required at runtime.

```sh
export GRAFITED_TOKEN=$(openssl rand -hex 32)
echo "$GRAFITED_TOKEN"
./build-release/grafite_synth --backend=coreaudio --listen=8765 --voices=16 --reserve=4
```

Open http://127.0.0.1:8765/ in a browser and enter the token.
Use the exact host, not localhost. Null backend permits silent
UI tests. ALSA uses --backend=alsa. With --midi=INDEX, physical
MIDI owns notes while UI parameters remain writable. With
--demo the UI permits Panic but no note or parameter writes. Verify
sliders (including ends),
live voice counts, mouse/touch and computer key note release,
including Z S X D C V G B H N J M (C4–B4) and
Q 2 W 3 E R 5 T 6 Y 7 U I (C5–C6). The physical QWERTY
positions are used (not character case or shifted characters).
Check chords, key repeat, blur, focus on text/range controls and
disabled but visible physical-MIDI monitoring. White keys must
retain equal width; black keys are opaque and centered at seams.
On narrow displays scroll the keyboard horizontally. Also check
pointer cancellation, all sound off, and reconnection after
stopping/restarting the service. Close the page only after
releasing virtual notes; if a connection is interrupted, reconnect
and use All sound off if needed. Multiple browser tabs share
the same virtual source; no independent note ownership.
Observe native stopped diagnostics after Ctrl-C. Never expose
this prototype to other hosts. See the [browser contract](../architecture/services-and-applications.md).

Run the existing HTTP integration script for asset/route/security
regression. Actual browser rendering and interactive usability
are manual checks; they are not covered by the Python test.

### Restart and MIDI troubleshooting

If --listen=8765 fails with Address already in use, inspect
`lsof -nP -iTCP:8765 -sTCP:LISTEN` and `pgrep -fl grafite_synth`.
Closing the browser does not stop the standalone service; Ctrl-C or the
authenticated shutdown endpoint does. SO_REUSEADDR enables
normal immediate restart once the old listener is gone; a
second live listener is rejected. Choose --listen=0 for an
OS-assigned port if desired (ready output reports the port).

When a physical keyboard produces no sound, check selected
midi_source_name and endpoint/address at startup, use --state,
then Ctrl-C and inspect stopped diagnostics. CoreMIDI callbacks,
packets, messages, accepted and delivered distinguish missing
input from parser/timestamp/queue rejection. ALSA received,
accepted and delivered provide analogous evidence. No activity
alone is not a failure; healthy=1 does not prove a connected
or transmitting keyboard. Test --demo or the native MIDI
example independently before changing DSP or backend code.

The HTTP test restarts on the same assigned port and checks
that concurrent listeners fail.

### Fixed multigraph hosting

```sh
./build-release/grafite_synth --self-test-multigraph
./build-release/grafite_synth --backend=coreaudio --listen=8765 --instruments=2 --voices=8 --reserve=2 --state
```

Set GRAFITED_TOKEN as for the single instrument. The first command
is deterministic/offline, requires no audio hardware or listener.
The second creates two independent instruments and one stereo
mixer graph (1/2 normalization). Use the existing authenticated
curl helpers (gget/gpost in manual testing, or curl with bearer
header) to access /v1/instruments/1 and /v1/instruments/2.
For example (BASE=http://127.0.0.1:8765/v1):

```sh
curl -fsS -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/1/notes/60?velocity=100"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/2/notes/67?velocity=100"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/2/parameters/10?value=500"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/2/panic"
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/instruments/1/notes/60?velocity=0"
```

With --midi=INDEX, instrument 1 is physical MIDI only and
instrument 2 accepts virtual notes; both accept parameter writes.
The browser selector can switch among the fixed instrument registry. --instruments=1
retains the original signal path. No clipping guarantee; keep
gain conservative. Do not combine N>1 with --demo or omit --listen.
The integration script covers null-backend multigraph isolation,
and CTest runs the deterministic mixer self-test.

## Shared instrument parameters

See the [native guide](native-validation.md) and [DSP contract](../architecture/dsp.md).
The standalone synth has independent MIDI and parameter queues; patch targets
and smoothed values are distinct. Explicit reset restores defaults, MIDI
CC120/121/123 preserve the patch. Use published state, not concurrent live
DSP reads. The browser handles resource selection and coalesced parameter
updates; no generic note ownership across clients.
