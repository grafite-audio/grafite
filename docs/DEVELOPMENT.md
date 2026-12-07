# Development workflow and conventions

Updated: 2026-12-02.

## Branch and change policy

The canonical repository is https://github.com/grafite-audio/grafite.
The active development branch is develop. The repository's main branch
is a validated checkpoint; synchronize it only on explicit authorization,
using fast-forward when possible. Never rewrite history or publish
releases implicitly. Continue subsequent development on develop.
The working method is direct GitHub collaboration with local builds and
hardware tests performed by the developer.

For each increment:

1. Read the actual remote develop HEAD, relevant source and tests; consult
   [architecture](ARCHITECTURE.md), [roadmap](ROADMAP.md) and
   [checkpoint](STATUS.md). Never use stale line numbers or infer local
   modifications from prior chat.
2. Agree on a bounded change and its acceptance criteria. Separate
   architectural decisions from implementation and unresolved proposals.
3. Apply contextual changes against the verified commit. Keep a coherent
   increment in a single commit when practical; avoid unrelated edits.
   Check the branch head before updating it. Do not force-push.
4. Report the commit, changed files, behavior and test commands, including
   risks or tests not run. Remote CI is not a substitute for local testing.
5. The developer synchronizes, builds and runs tests. Do not advance to the
   next code increment until results are confirmed or failures resolved.
6. Record validated progress and the next step in STATUS.md. Update the
   architecture or roadmap when decisions change.

Prefer complete functional increments over micro-increments. Combine
closely coupled API declarations, implementation, tests and relevant
documentation when they share one acceptance gate. Split changes at
independent architectural contracts, risky runtime transitions or
validation dependencies. Never reduce test coverage or advance an
unvalidated code increment merely to shorten the workflow.

For a local patch fallback, use unique contextual anchors or a unified diff
against an explicitly verified base commit. Do not rely on line numbers
alone. A custom runner is not required for the current GitHub workflow.

## Multi-instrument frontend regression

Run `node tests/runtime/grafited_web.cjs` (Node.js is optional and
development-only). CTest registers it when node/nodejs is found.
Use `grafited --backend=null --instruments=4 --listen=8765 --state`
with GRAFITED_TOKEN set. In the browser, switch while holding a note
and after changing a parameter. Check distinct parameter targets,
voice release on the old resource, scoped panic and the single-
instrument configuration. The null backend does not validate sound,
physical MIDI, device deadlines or latency. Record these separately.

## Module registry regression

The module registry is setup-only. Run
`ctest --test-dir build -R '^module_registry

```sh
git status --short
git switch develop
git pull --ff-only origin develop
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

With CMake/CTest 3.16–3.19, use the equivalent subshell command:

```sh
(cd build && ctest --output-on-failure)
```

This preserves the current shell directory. Select a C++20-capable
compiler at initial configuration; GCC 10.5 has been validated on
Linux Mint 20.3, while GCC 9.4 lacks std::span.

Resolve local uncommitted changes or divergence before pulling; never
discard them automatically. Debug mode is intentional because the existing
tests rely on assert. CI builds/tests Ubuntu GCC, Ubuntu Clang and macOS
Apple Clang. CoreAudio examples build on macOS only; execution on physical
audio devices is not covered by CI.

For changes touching the execution or I/O path, repeat the native loopback
with the same device/rate/buffer settings as the previous baseline:

```sh
./build/grafite_coreaudio_engine_loopback \
    --monitor --drift --duration 30 --window 10
```

Use a low speaker volume or headphones to avoid acoustic feedback.
Inspect input/output callback counts and errors, FIFO occupancy, drift,
dropped frames, underflow/overflow and recovery. Repeat the longer
600-second run when changing scheduling, clocks or buffering. Record
configuration and results rather than relying solely on a successful exit.
Hardware-dependent results must come from an actual local run.

## Native MIDI input validation (macOS)

The optional GRAFITE_BUILD_COREMIDI target defaults ON on macOS and
is independent of CoreAudio. After the Debug build and CTest:

```sh
./build/grafite_coremidi_input --list
./build/grafite_coremidi_input 0 15
```

Select the listed source index and play notes/controllers during the
monitor. This runs a paced event-only Engine, not an audio device.
Compare accepted/delivered and late/drop/rejection counters; native
timestamps may be zero (explicit fallback). Stop is terminal and the
example drains the remaining nominal lookahead after disconnect.
Physical audio latency and live hardware sample accuracy are not tested.

## Native MIDI input validation (Linux)

With GRAFITE_BUILD_ALSA=ON and examples enabled:

```sh
aconnect -l
./build/linux-debug/grafite_alsa_midi_input --list
./build/linux-debug/grafite_alsa_midi_input 0 15
```

Select the actual listed source index. Play note on/off, sustain, wheel
and pitch bend during the monitor. Arrival timestamps are explicit for
every translated event. Check accepted > 0, accepted == delivered,
zero late, destination drops, invalid, queue rejections, overruns and
cleanup errors. Unsupported events are counted separately. No audio
device opened; no hardware timestamp or physical latency claim.
A MIDI Through port alone needs an actual sender to generate events.
For arrival-time streams, timing_adjustments/max_adjustment_frames
report forward corrections caused by changing clock anchors. A nonzero
correction is not a lost event; inspect magnitude and listening quality.
last_rejected_status/data1/data2 identify the last translated message
rejected by scheduling (-1 if unavailable; decimal byte values).

## Native synthesis validation (Linux)

With ALSA/examples enabled, select the actual source index:

```sh
./build/linux-release/grafite_alsa_midi_synth --list
./build/linux-release/grafite_alsa_midi_synth 0 30 0.1 1 sine --profile
./build/linux-release/grafite_alsa_midi_synth 0 30 0.1 1 sine --voices=2 --profile
./build/linux-release/grafite_alsa_midi_synth 0 30 0.1 1 saw lp 1200 0.707 --mod=all --voices=16 --profile
```

All existing macOS synth options are shared; Linux accepts --output=PCM
(default default). Keep volume low, exercise overlapping notes, sustain,
wheel and bend, release keys/pedal before the end. Finite PCM playback
runs for requested seconds + 3 seconds, allowing startup and drain;
MIDI interval starts after the initial clock and 150 ms settle. Compare
accepted/delivered, zero late/drop/rejection/XRUN/error counters, exact
frame accounting, nonzero finite audio, final idle voice counts. The
example returns failure for silent output, missing events, incomplete
session/tail or non-idle polyphony. A null PCM is not a paced live device.
Profiling is nominal DSP wall time, not measured physical latency.
For a short diagnostic run append --trace=/tmp/grafite-mono (last
option, at most 120 s). After playback joins, .events.csv contains
DSP ingress MIDI bytes in decimal and corresponding mono controls,
.blocks.csv records end-of-block controls/peak and .wav contains
channel 0 before PCM. Final mono gate/envelope/idle and silence are
checked even without trace. Trace collection is bounded and adds
processing overhead; use it for diagnosis rather than benchmarking.

## First native synthesis voice (macOS)

With both GRAFITE_BUILD_COREMIDI and GRAFITE_BUILD_COREAUDIO enabled:

```sh
./build/grafite_coremidi_synth --list
./build/grafite_coremidi_synth 0 30 0.1 1
```

Arguments: source index, duration seconds, linear output gain (0..1),
MIDI channel (1..16). Use low output volume and release all keys
before the end. Verify note selection, legato, release and audibility.
Check nonzero finite RMS/peak, MIDI acceptance/delivery and zero late,
drop, cleanup and invalid audio callback counts. Compare processed
and requested frames. The 1.25 s post-MIDI tail is a bounded example
delay, not a guarantee of draining or a physical latency measurement.

The optional fifth argument selects sine (default), triangle, saw or
square. Example:

```sh
./build/grafite_coremidi_synth 0 30 0.1 1 saw
```

Compare all four waveforms, including upper notes. Inspect startup_ms
for initialization delays; these are not MIDI-to-audio latency.

The optional filter arguments are mode (off, lp, hp, bp, notch),
cutoff in Hz and Q. Existing commands omit these and bypass filtering.
Use low gain, especially for high Q (resonant amplification):

```sh
./build/grafite_coremidi_synth 0 20 0.05 1 saw lp 1000 0.707
./build/grafite_coremidi_synth 0 20 0.03 1 saw lp 1000 4
./build/grafite_coremidi_synth 0 20 0.05 1 saw hp 2000 0.707
```

Check finite output, no MIDI/audio losses, audible spectral changes.
Filtered peak is not guaranteed below the configured output gain.

The optional final --mod= argument selects off (default), vibrato,
tremolo, wah or all. Hold a note for several LFO cycles. Wah/all
require an active filter. Keep playback gain low:

```sh
./build/grafite_coremidi_synth 0 20 0.05 1 sine --mod=vibrato
./build/grafite_coremidi_synth 0 20 0.05 1 sine --mod=tremolo
./build/grafite_coremidi_synth 0 20 0.03 1 saw lp 1000 2 --mod=wah
./build/grafite_coremidi_synth 0 20 0.03 1 saw lp 1000 2 --mod=all
```

Pitch bend (default +/-2 semitones) and sustain are active in all
modes. --bend=N sets the range, and --mod=wheel makes CC1 control
vibrato depth. Options can appear in either order after positional
arguments. Example:

```sh
./build/grafite_coremidi_synth 0 30 0.05 1 sine --mod=wheel --bend=12
```

Hold a note, move bend and wheel, and test pedal-down note release
and pedal-up fallback. CC120/121/123 can be tested using a controller
that emits them; portable tests do not require hardware.

## Native polyphonic synthesis (macOS)

Use the same grafite_coremidi_synth executable and append --voices=N
(1..128). Omission preserves legacy mono legato. All previous options
remain available; named options may appear in any order after positional
arguments. Start with low hardware volume; gain is master amplitude
divided by configured capacity, not the current active count.

```sh
./build/grafite_coremidi_synth --list
./build/grafite_coremidi_synth 0 30 0.1 1 sine --voices=8
./build/grafite_coremidi_synth 0 30 0.1 1 saw lp 1000 0.707 --voices=16 --mod=all
./build/grafite_coremidi_synth 0 30 0.1 1 triangle --voices=8 --mod=wheel --bend=12
./build/grafite_coremidi_synth 0 30 0.1 1 sine --voices=2
```

Play chords and arpeggios, release individual keys, test sustain and
pedal-up, pitch bend and wheel on chords, then exceed capacity with the
two-voice configuration. Old Note Offs must not release reassigned
voices. Hard stealing can click. If all keys and pedal are released
well before stop, expect idle=capacity, active=0, releasing=0.
Inspect finite nonzero RMS/peak, MIDI accepted/delivered counts and
late/drop/rejection counters, matching requested/DSP frames and zero
invalid audio callbacks. The final slot counts are not allocation
history. No CPU deadline or physical latency measurement is made.
Repeat the legacy mono command as a regression check.

## Processing profiling and offline polyphony benchmark

Use a separate Release build for performance; Debug remains the test
configuration because assertions are currently disabled by NDEBUG.

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release \
    -DGRAFITE_BUILD_COREMIDI=ON -DGRAFITE_BUILD_COREAUDIO=ON &&
cmake --build build-release --parallel &&
./build-release/grafite_polyphony_benchmark 1000 512 48000 > polyphony.csv
```

Arguments: measured blocks (1..100000), frames (16..4096), sample rate
(8000..192000). Sweeps 1,2,4,8,16,32,64,128 fully occupied voices,
simple sine and full saw/LP/all-modulation, each held or traffic.
Traffic per block is a same-pitch steal/stale release plus eight
sample-offset pitch bend events. No hardware needed. First initialize and
warm up, then measure adapter calls; event injection and output checks
outside timed region. CSV includes mean/max/P95/P99/P99.9 microseconds,
mean/P99/max nominal load, budget exceedances, peak active, steals and RMS.
No performance thresholds in CI. The smoke test checks functional saturation.
Repeat at smaller frame sizes and multiple runs; results are machine/build
specific. Offline throughput is not a native real-time guarantee.

```sh
./build-release/grafite_coremidi_synth 0 30 0.1 1 sine --voices=2 --profile
./build-release/grafite_coremidi_synth 0 30 0.1 1 saw lp 1000 0.707 --voices=16 --mod=all --profile
```

Release all keys and pedal several seconds before the end. Inspect final
idle/active/releasing, pressed, sustain, pending_stolen, remaining_voice,
peak_active, peak_occupied, steals and Note Off counters. An active slot
with pressed=0 may be sustain-held. An unmatched Note Off is not in itself
a lost event (e.g. after CC120/123). Profiling includes adapter, event
ingress and meter, not backend work; opt-in wall time comparison against
actual frame count / sample rate. Quantiles use retained prefix, all other
timing totals cover all blocks. If retained < blocks, quantiles are not
whole-run. over_budget is not an actual deadline miss count. Profiling adds
clock and storage overhead; do not infer physical MIDI latency.

## Native smoothing and mix comparison

Native synth examples default to 5 ms of scalar/legato velocity smoothing.
Append --smooth-ms=0 for the previous immediate behavior. Polyphonic
examples retain capacity normalization by default; --mix=sqrt and
--mix=unity choose fixed alternative divisors. Start with low gain
when testing these policies; coherent voice sums can exceed unity.
The options apply to both CoreMIDI and ALSA synths.

## Native voice stealing transition

Polyphonic native examples default to a 3 ms last-sample blend. Compare
--steal-ms=0 and --steal-ms=3 with --voices=2, deliberately exceeding
capacity. --voices=1 also exercises the polyphonic allocator; omitting
--voices selects the separate monophonic legato controller.
Release every key and pedal well before the test ends. Inspect
steals, steal_transitions, pending_transitions, final idle/debt and
processing load. The number of transitions need not equal steals
when several assignments occur at one sample.

Offline Release A/B (same scalar smoothing, capacity and workload):
grafite_polyphony_benchmark 1000 512 48000 0
grafite_polyphony_benchmark 1000 512 48000 3
The optional last argument is integer milliseconds in [0,100].
The CSV appends steal_ms and steal_transitions. Do not equate offline
throughput with native hardware deadlines.

## Native waveform overlap

Opt in with --reserve=4 --overlap-ms=10. A positive --steal-ms
(default 3) is required for the fallback; reserve zero retains the
previous sample-blend mode, or --steal-ms=0 selects hard stealing.
Compare --voices=1 --reserve=0 and --voices=1 --reserve=1; play
overlapping notes deliberately. Then try --voices=2 --reserve=1,
rapid repeated steals, sustain and release. Counters:
overlap_transitions, overlap_fallbacks, peak_tails, active_tails and
pending_transitions. At natural stop the last two must be zero.

The benchmark accepts optional RESERVE and OVERLAP_MS after STEAL_MS:
grafite_polyphony_benchmark 1000 512 48000 3 0 10
grafite_polyphony_benchmark 1000 512 48000 3 4 10
For a stress case with frequent reserve saturation:
grafite_polyphony_benchmark 1000 128 48000 3 1 10
Each produces the same voice/preset/workload matrix with additional
CSV columns. Compare reserve versus no reserve with otherwise equal
settings; peak tails and fallback counts reveal actual workload.
Watch peaks, use a conservative master gain, and do not infer native
deadline compliance from offline processing alone.

## State publication

Before compiling a graph, call poly.enable_state_publication().
On a single application/consumer thread, call poly.read_state().
The returned pointer remains valid until that consumer's next
read; copy the payload on that thread to retain it. Do not read
the live allocator, parameters or graph state concurrently. Enable
only before prepare, and stop processing/reader before teardown.
The latest-value mailbox may skip frames; use sequence and frame_end
for freshness, not as a reliable event log.

Native polyphonic synths accept --state to enable and display
snapshots at about 10 Hz while audio is running. For example:
grafite_coremidi_synth 0 30 0.1 1 sine --voices=2 --reserve=1 --state
Use rapid overlapping notes and sustain, then release all keys.
Check frame_end and sequence advance, active/releasing/notes and
tail counts remain coherent; final stopped diagnostics still apply.

## MIDI CC and application control

Polyphonic native examples accept --cc-map and --control-demo.
Both imply --state; neither changes the default behavior when absent.
--cc-map installs the following example bindings when the parameter
exists (not a universal MIDI standard):
7 master gain 0..initial CLI gain (skip if zero);
74 cutoff 20..10000 Hz logarithmic; 71 Q 0.1..10 logarithmic;
73 attack, 75 decay, 72 release 0..1 s; 70 sustain 0..1;
76 vibrato rate 0..20 Hz; 77 vibrato depth 0..0.1.
CC1, CC64 and channel-mode semantics remain unchanged.
Move an assigned knob while holding notes and observe mapped_cc and
parameter target values in the state output. Without suitable
hardware use --control-demo; gain alternates between a quarter
and all of initial CLI gain, cutoff (if enabled) 300/3000 Hz.
Use either source alone for comparison; when both are enabled, the
demo will overwrite targets on its next update. Equal-offset external
parameter events take precedence over MIDI CC events.

Example:
grafite_coremidi_synth 0 30 0.1 1 saw lp 1000 0.707 --voices=16 --reserve=4 --mix=sqrt --control-demo --profile
The control demo requires control_accepted > 0, accepted == delivered,
no rejections, late events or drops for success. Adjustments are
reported separately. No MIDI knob is required for this test.

## Runtime Host and native session lifecycle

The native synths now use RuntimeHost and RuntimeSession<Driver>.
Build a prepared ExecutionDomain with qualified bus addresses,
bind event queues before first start, then construct the selected
driver on the control thread, borrowing host.processor() (possibly
through a metering/profiling decorator). Start via session.start().
Create native MIDI producers only after a clock anchor is published;
stop them before session.stop() (CoreAudio) or session.wait() (finite
ALSA). Inspect native diagnostics and host.stopped_frame_position()
only after processing quiesces. For a second run destroy old native
resources, stop producers, reset the host and create a fresh session.
Do not access the live domain/diagnostic buffers from a GUI.

Run the new hardware-independent test in Debug and Release:
ctest --test-dir build -R '^runtime_host

The optional final control argument to connect_polyphonic_voice is a
GraphEventInputId, distinct from MIDI. Connect EventIngress to this bus
and submit ParameterEvent::make(0, id, value) with the absolute target
frame. Graph metadata lists only enabled controls and their ranges.
For example, cutoff ID 10 is Hz, Q ID 11 is a ratio. Master gain ID 1
is 0..1, divided by pool capacity. An explicit Engine reset restores
defaults; MIDI CC120/121/123 preserve patch settings. Direct value inspection is processing-owner/stopped only; live clients
use snapshots. Native --cc-map and --control-demo are available.
Run shared_voice_parameters and dynamic_synthesis_parameters CTests for
exact sample and lifecycle checks. ADSR IDs 30..33 (seconds/ratio),
depth IDs 40..42 (ratio/ratio/Hz); see ARCHITECTURE.md 5.9.14.
Durations take effect on stage entry; sustain remains a step.
Modulation depth may use opt-in parameter smoothing. The full graph exposes 13 parameter descriptors.

## Native loopback benchmark sweeps

From the repository root, after building the intended revision, run:

```sh
python3 develop/loopback_sweep.py --backend coreaudio \
    --targets 1200 960 720 480
```

The Python 3.8+ standard-library runner creates a unique directory under
develop/output/loopback (ignored by Git). Only the summary.txt path is
printed to the terminal; the summary contains exact commands, Git HEAD,
working-tree status, host, selected diagnostics and per-run exit codes.
Each invocation of the native executable has a complete separate log.
The runner stops at the first failure by default; --repeat N repeats
each target, and --continue-on-failure explicitly disables fail-fast.
It returns nonzero on any failed run. --output-dir overrides the root
of the report directory. --build-dir selects an existing build; default
build for CoreAudio and build-gcc10 for ALSA. The script does not build
or verify that a binary corresponds to the recorded Git revision.

ALSA example (only on supported hardware):

```sh
python3 develop/loopback_sweep.py --backend alsa \
    --targets 9600 4800 --pcm-period 512 --pcm-buffer 2048
```

Use --help for additional arguments. The runner is multigraph,
adaptive by default (--fixed disables adaptation), with low gain 0.1.
Use headphones and low output volume. A target sweep is not a direct
latency measurement. Run the runner's hardware-independent tests with:

```sh
python3 -m unittest discover -s develop/tests
```

## Code conventions

- C++20, CMake, portable core, explicit platform isolation.
- Match surrounding source layout: four-space indentation, snake_case
  methods/variables, PascalCase types, lower-case snake_case filenames,
  include guards and existing namespaces (grafite, grafite::io,
  grafite::event as appropriate).
- Use English code comments and documentation, Doxygen-style public
  API comments, existing copyright/project header and SPDX
  LGPL-3.0-or-later for new C++ source files.
- Prefer explicit ownership (RAII, move-only owning objects, non-owning
  buffer views) and typed identifiers. Document lifetime, preconditions,
  thread context, allocation and exception contracts.
- Keep real-time paths allocation-free, non-blocking and noexcept;
  perform potentially failing setup on the control side. Avoid hidden
  I/O, logging, structural lookups or unsafe concurrent state access.
- Preserve variable-block and zero-frame semantics. Do not introduce
  unnecessary intermediate buffering or fixed channel assumptions in
  the portable DSP core.
- Add focused deterministic tests for behavior, boundary conditions and
  regressions. Use the existing test organization and CTest naming
  patterns; introduce tooling/dependencies only with justification.

The existing project is predominantly header-only (grafite_core is an
INTERFACE CMake target). Do not reorganize into compiled libraries as part
of an unrelated increment. Existing empty source/backend directories are
scaffolding, not functioning backends.

## Documentation maintenance

README.md is the public entry point and brief status overview.
ARCHITECTURE.md defines durable contracts and distinguishes current from
future behavior. ROADMAP.md describes priorities. This file describes how
to work. STATUS.md is the rolling handover and validation checkpoint.
Avoid duplicated detailed architecture; link to the authoritative file.
Use ordinary English Markdown with relative repository links.
 --output-on-failure
Existing full suites and native commands remain the regression gate.
Check legacy mono and full polyphonic control-demo runs, final idle,
no invalid/nonfinite samples and control queue delivery; no special
runtime command-line options were introduced. ALSA finite playback
and trace paths retain the previous acceptance checks.

## Initial grafited service

Build with GRAFITE_BUILD_DAEMON=ON (default); native backends
remain optional. grafited --help lists the compiled backends.
No hardware required for these checks:

```sh
./build-release/grafited --self-test
./build-release/grafited --backend=null --seconds=2 --demo --state
./build-release/grafited --backend=null --state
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
./build-release/grafited --backend=coreaudio --seconds=2 --demo --state
./build-release/grafited --list-midi --backend=coreaudio
./build-release/grafited --backend=coreaudio --midi=0 --state --cc-map
```

Choose the actual source index from enumeration. Play notes and
release keys; Ctrl-C to stop. Repeat startup/shutdown. No external
MIDI required for demo. ALSA equivalents use --backend=alsa
and optional --pcm=NAME. Do not select ALSA null for live service;
use explicit --backend=null. Linux continuous mode is exercised
by the alsa_playback CTest against the null PCM. Native device
selection, XRUN and MIDI diagnostics are not a full hardware test.

## Local HTTP control v1

Run with a random token in the environment:
```sh
export GRAFITED_TOKEN=$(openssl rand -hex 32)
./build-release/grafited --backend=null --listen=8765 --state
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
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/shutdown"
```
202 means queued, not applied. Poll state after scheduling lead.
Use native backend for audio. With --midi=INDEX, virtual MIDI/panic
returns 409 but parameter control works. Demo rejects both writes.
Do not expose the prototype via forwarding or a reverse proxy.
Do not commit the credential.

Automated integration (ephemeral port, random token):
```sh
python3 tests/runtime/grafited_http.py ./build-release/grafited
```
CTest grafited_local_http is registered when Python3 is available.
Checks separate connections, auth, Host/Origin, schema, state,
parameter validation, note lifecycle, panic, ownership conflicts,
slow-peer deadline and shutdown. See ARCHITECTURE.md 6.6.

## First web frontend

Build grafited normally; HTML/CSS/JS are embedded during CMake
configuration and rebuilt when changed. No npm, Node.js or
additional service required at runtime.

```sh
export GRAFITED_TOKEN=$(openssl rand -hex 32)
echo "$GRAFITED_TOKEN"
./build-release/grafited --backend=coreaudio --listen=8765 --voices=16 --reserve=4
```

Open http://127.0.0.1:8765/ in a browser and enter the token.
Use the exact host, not localhost. Null backend permits silent
UI tests. ALSA uses --backend=alsa. With --midi=INDEX, physical
MIDI owns notes while UI parameters remain writable. With
--demo the UI is read-only. Verify sliders (including ends),
live voice counts, mouse/touch and computer key note release,
chords, blur/cancel, all sound off, and reconnection after
stopping/restarting the service. Close the page only after
releasing virtual notes; if a connection is interrupted, reconnect
and use All sound off if needed. Multiple browser tabs share
the same virtual source; no independent note ownership.
Observe native stopped diagnostics after Ctrl-C. Never expose
this prototype to other hosts. See ARCHITECTURE.md 6.7.

Run the existing HTTP integration script for asset/route/security
regression. Actual browser rendering and interactive usability
are manual checks; they are not covered by the Python test.

### Restart and MIDI troubleshooting

If --listen=8765 fails with Address already in use, inspect
`lsof -nP -iTCP:8765 -sTCP:LISTEN` and `pgrep -fl grafited`.
Closing the browser does not stop the daemon; Ctrl-C or the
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

The HTTP test now restarts on the same assigned port and checks
that concurrent listeners fail.

### Fixed multigraph hosting

```sh
./build-release/grafited --self-test-multigraph
./build-release/grafited --backend=coreaudio --listen=8765 --instruments=2 --voices=8 --reserve=2 --state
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
The current browser controls instrument 1 only. --instruments=1
retains the original signal path. No clipping guarantee; keep
gain conservative. Do not combine N>1 with --demo or omit --listen.
The integration script covers null-backend multigraph isolation,
and CTest runs the deterministic mixer self-test.

## Shared instrument parameters

The optional final control argument to connect_polyphonic_voice is a
GraphEventInputId, distinct from MIDI. Connect EventIngress to this bus
and submit ParameterEvent::make(0, id, value) with the absolute target
frame. Graph metadata lists only enabled controls and their ranges.
For example, cutoff ID 10 is Hz, Q ID 11 is a ratio. Master gain ID 1
is 0..1, divided by pool capacity. An explicit Engine reset restores
defaults; MIDI CC120/121/123 preserve patch settings. Current values are
processing-owner/stopped inspection only. No live CLI/GUI mapping yet.
Run shared_voice_parameters and dynamic_synthesis_parameters CTests for
exact sample and lifecycle checks. ADSR IDs 30..33 (seconds/ratio),
depth IDs 40..42 (ratio/ratio/Hz); see ARCHITECTURE.md 5.9.14.
Durations take effect on stage entry. Depth and sustain updates are
steps, not smoothed. The full graph exposes 13 parameter descriptors.

## Native loopback benchmark sweeps

From the repository root, after building the intended revision, run:

```sh
python3 develop/loopback_sweep.py --backend coreaudio \
    --targets 1200 960 720 480
```

The Python 3.8+ standard-library runner creates a unique directory under
develop/output/loopback (ignored by Git). Only the summary.txt path is
printed to the terminal; the summary contains exact commands, Git HEAD,
working-tree status, host, selected diagnostics and per-run exit codes.
Each invocation of the native executable has a complete separate log.
The runner stops at the first failure by default; --repeat N repeats
each target, and --continue-on-failure explicitly disables fail-fast.
It returns nonzero on any failed run. --output-dir overrides the root
of the report directory. --build-dir selects an existing build; default
build for CoreAudio and build-gcc10 for ALSA. The script does not build
or verify that a binary corresponds to the recorded Git revision.

ALSA example (only on supported hardware):

```sh
python3 develop/loopback_sweep.py --backend alsa \
    --targets 9600 4800 --pcm-period 512 --pcm-buffer 2048
```

Use --help for additional arguments. The runner is multigraph,
adaptive by default (--fixed disables adaptation), with low gain 0.1.
Use headphones and low output volume. A target sweep is not a direct
latency measurement. Run the runner's hardware-independent tests with:

```sh
python3 -m unittest discover -s develop/tests
```

## Code conventions

- C++20, CMake, portable core, explicit platform isolation.
- Match surrounding source layout: four-space indentation, snake_case
  methods/variables, PascalCase types, lower-case snake_case filenames,
  include guards and existing namespaces (grafite, grafite::io,
  grafite::event as appropriate).
- Use English code comments and documentation, Doxygen-style public
  API comments, existing copyright/project header and SPDX
  LGPL-3.0-or-later for new C++ source files.
- Prefer explicit ownership (RAII, move-only owning objects, non-owning
  buffer views) and typed identifiers. Document lifetime, preconditions,
  thread context, allocation and exception contracts.
- Keep real-time paths allocation-free, non-blocking and noexcept;
  perform potentially failing setup on the control side. Avoid hidden
  I/O, logging, structural lookups or unsafe concurrent state access.
- Preserve variable-block and zero-frame semantics. Do not introduce
  unnecessary intermediate buffering or fixed channel assumptions in
  the portable DSP core.
- Add focused deterministic tests for behavior, boundary conditions and
  regressions. Use the existing test organization and CTest naming
  patterns; introduce tooling/dependencies only with justification.

The existing project is predominantly header-only (grafite_core is an
INTERFACE CMake target). Do not reorganize into compiled libraries as part
of an unrelated increment. Existing empty source/backend directories are
scaffolding, not functioning backends.

## Documentation maintenance

README.md is the public entry point and brief status overview.
ARCHITECTURE.md defines durable contracts and distinguishes current from
future behavior. ROADMAP.md describes priorities. This file describes how
to work. STATUS.md is the rolling handover and validation checkpoint.
Avoid duplicated detailed architecture; link to the authoritative file.
Use ordinary English Markdown with relative repository links.
 --output-on-failure`
in Debug and Release, in addition to the complete regression.
The test covers native and custom factories, typed defaults, invalid
configuration, instance metadata and factory-created graph execution.
No physical audio or MIDI device is required.

## Local build and verification

```sh
git status --short
git switch develop
git pull --ff-only origin develop
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

With CMake/CTest 3.16–3.19, use the equivalent subshell command:

```sh
(cd build && ctest --output-on-failure)
```

This preserves the current shell directory. Select a C++20-capable
compiler at initial configuration; GCC 10.5 has been validated on
Linux Mint 20.3, while GCC 9.4 lacks std::span.

Resolve local uncommitted changes or divergence before pulling; never
discard them automatically. Debug mode is intentional because the existing
tests rely on assert. CI builds/tests Ubuntu GCC, Ubuntu Clang and macOS
Apple Clang. CoreAudio examples build on macOS only; execution on physical
audio devices is not covered by CI.

For changes touching the execution or I/O path, repeat the native loopback
with the same device/rate/buffer settings as the previous baseline:

```sh
./build/grafite_coreaudio_engine_loopback \
    --monitor --drift --duration 30 --window 10
```

Use a low speaker volume or headphones to avoid acoustic feedback.
Inspect input/output callback counts and errors, FIFO occupancy, drift,
dropped frames, underflow/overflow and recovery. Repeat the longer
600-second run when changing scheduling, clocks or buffering. Record
configuration and results rather than relying solely on a successful exit.
Hardware-dependent results must come from an actual local run.

## Native MIDI input validation (macOS)

The optional GRAFITE_BUILD_COREMIDI target defaults ON on macOS and
is independent of CoreAudio. After the Debug build and CTest:

```sh
./build/grafite_coremidi_input --list
./build/grafite_coremidi_input 0 15
```

Select the listed source index and play notes/controllers during the
monitor. This runs a paced event-only Engine, not an audio device.
Compare accepted/delivered and late/drop/rejection counters; native
timestamps may be zero (explicit fallback). Stop is terminal and the
example drains the remaining nominal lookahead after disconnect.
Physical audio latency and live hardware sample accuracy are not tested.

## Native MIDI input validation (Linux)

With GRAFITE_BUILD_ALSA=ON and examples enabled:

```sh
aconnect -l
./build/linux-debug/grafite_alsa_midi_input --list
./build/linux-debug/grafite_alsa_midi_input 0 15
```

Select the actual listed source index. Play note on/off, sustain, wheel
and pitch bend during the monitor. Arrival timestamps are explicit for
every translated event. Check accepted > 0, accepted == delivered,
zero late, destination drops, invalid, queue rejections, overruns and
cleanup errors. Unsupported events are counted separately. No audio
device opened; no hardware timestamp or physical latency claim.
A MIDI Through port alone needs an actual sender to generate events.
For arrival-time streams, timing_adjustments/max_adjustment_frames
report forward corrections caused by changing clock anchors. A nonzero
correction is not a lost event; inspect magnitude and listening quality.
last_rejected_status/data1/data2 identify the last translated message
rejected by scheduling (-1 if unavailable; decimal byte values).

## Native synthesis validation (Linux)

With ALSA/examples enabled, select the actual source index:

```sh
./build/linux-release/grafite_alsa_midi_synth --list
./build/linux-release/grafite_alsa_midi_synth 0 30 0.1 1 sine --profile
./build/linux-release/grafite_alsa_midi_synth 0 30 0.1 1 sine --voices=2 --profile
./build/linux-release/grafite_alsa_midi_synth 0 30 0.1 1 saw lp 1200 0.707 --mod=all --voices=16 --profile
```

All existing macOS synth options are shared; Linux accepts --output=PCM
(default default). Keep volume low, exercise overlapping notes, sustain,
wheel and bend, release keys/pedal before the end. Finite PCM playback
runs for requested seconds + 3 seconds, allowing startup and drain;
MIDI interval starts after the initial clock and 150 ms settle. Compare
accepted/delivered, zero late/drop/rejection/XRUN/error counters, exact
frame accounting, nonzero finite audio, final idle voice counts. The
example returns failure for silent output, missing events, incomplete
session/tail or non-idle polyphony. A null PCM is not a paced live device.
Profiling is nominal DSP wall time, not measured physical latency.
For a short diagnostic run append --trace=/tmp/grafite-mono (last
option, at most 120 s). After playback joins, .events.csv contains
DSP ingress MIDI bytes in decimal and corresponding mono controls,
.blocks.csv records end-of-block controls/peak and .wav contains
channel 0 before PCM. Final mono gate/envelope/idle and silence are
checked even without trace. Trace collection is bounded and adds
processing overhead; use it for diagnosis rather than benchmarking.

## First native synthesis voice (macOS)

With both GRAFITE_BUILD_COREMIDI and GRAFITE_BUILD_COREAUDIO enabled:

```sh
./build/grafite_coremidi_synth --list
./build/grafite_coremidi_synth 0 30 0.1 1
```

Arguments: source index, duration seconds, linear output gain (0..1),
MIDI channel (1..16). Use low output volume and release all keys
before the end. Verify note selection, legato, release and audibility.
Check nonzero finite RMS/peak, MIDI acceptance/delivery and zero late,
drop, cleanup and invalid audio callback counts. Compare processed
and requested frames. The 1.25 s post-MIDI tail is a bounded example
delay, not a guarantee of draining or a physical latency measurement.

The optional fifth argument selects sine (default), triangle, saw or
square. Example:

```sh
./build/grafite_coremidi_synth 0 30 0.1 1 saw
```

Compare all four waveforms, including upper notes. Inspect startup_ms
for initialization delays; these are not MIDI-to-audio latency.

The optional filter arguments are mode (off, lp, hp, bp, notch),
cutoff in Hz and Q. Existing commands omit these and bypass filtering.
Use low gain, especially for high Q (resonant amplification):

```sh
./build/grafite_coremidi_synth 0 20 0.05 1 saw lp 1000 0.707
./build/grafite_coremidi_synth 0 20 0.03 1 saw lp 1000 4
./build/grafite_coremidi_synth 0 20 0.05 1 saw hp 2000 0.707
```

Check finite output, no MIDI/audio losses, audible spectral changes.
Filtered peak is not guaranteed below the configured output gain.

The optional final --mod= argument selects off (default), vibrato,
tremolo, wah or all. Hold a note for several LFO cycles. Wah/all
require an active filter. Keep playback gain low:

```sh
./build/grafite_coremidi_synth 0 20 0.05 1 sine --mod=vibrato
./build/grafite_coremidi_synth 0 20 0.05 1 sine --mod=tremolo
./build/grafite_coremidi_synth 0 20 0.03 1 saw lp 1000 2 --mod=wah
./build/grafite_coremidi_synth 0 20 0.03 1 saw lp 1000 2 --mod=all
```

Pitch bend (default +/-2 semitones) and sustain are active in all
modes. --bend=N sets the range, and --mod=wheel makes CC1 control
vibrato depth. Options can appear in either order after positional
arguments. Example:

```sh
./build/grafite_coremidi_synth 0 30 0.05 1 sine --mod=wheel --bend=12
```

Hold a note, move bend and wheel, and test pedal-down note release
and pedal-up fallback. CC120/121/123 can be tested using a controller
that emits them; portable tests do not require hardware.

## Native polyphonic synthesis (macOS)

Use the same grafite_coremidi_synth executable and append --voices=N
(1..128). Omission preserves legacy mono legato. All previous options
remain available; named options may appear in any order after positional
arguments. Start with low hardware volume; gain is master amplitude
divided by configured capacity, not the current active count.

```sh
./build/grafite_coremidi_synth --list
./build/grafite_coremidi_synth 0 30 0.1 1 sine --voices=8
./build/grafite_coremidi_synth 0 30 0.1 1 saw lp 1000 0.707 --voices=16 --mod=all
./build/grafite_coremidi_synth 0 30 0.1 1 triangle --voices=8 --mod=wheel --bend=12
./build/grafite_coremidi_synth 0 30 0.1 1 sine --voices=2
```

Play chords and arpeggios, release individual keys, test sustain and
pedal-up, pitch bend and wheel on chords, then exceed capacity with the
two-voice configuration. Old Note Offs must not release reassigned
voices. Hard stealing can click. If all keys and pedal are released
well before stop, expect idle=capacity, active=0, releasing=0.
Inspect finite nonzero RMS/peak, MIDI accepted/delivered counts and
late/drop/rejection counters, matching requested/DSP frames and zero
invalid audio callbacks. The final slot counts are not allocation
history. No CPU deadline or physical latency measurement is made.
Repeat the legacy mono command as a regression check.

## Processing profiling and offline polyphony benchmark

Use a separate Release build for performance; Debug remains the test
configuration because assertions are currently disabled by NDEBUG.

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release \
    -DGRAFITE_BUILD_COREMIDI=ON -DGRAFITE_BUILD_COREAUDIO=ON &&
cmake --build build-release --parallel &&
./build-release/grafite_polyphony_benchmark 1000 512 48000 > polyphony.csv
```

Arguments: measured blocks (1..100000), frames (16..4096), sample rate
(8000..192000). Sweeps 1,2,4,8,16,32,64,128 fully occupied voices,
simple sine and full saw/LP/all-modulation, each held or traffic.
Traffic per block is a same-pitch steal/stale release plus eight
sample-offset pitch bend events. No hardware needed. First initialize and
warm up, then measure adapter calls; event injection and output checks
outside timed region. CSV includes mean/max/P95/P99/P99.9 microseconds,
mean/P99/max nominal load, budget exceedances, peak active, steals and RMS.
No performance thresholds in CI. The smoke test checks functional saturation.
Repeat at smaller frame sizes and multiple runs; results are machine/build
specific. Offline throughput is not a native real-time guarantee.

```sh
./build-release/grafite_coremidi_synth 0 30 0.1 1 sine --voices=2 --profile
./build-release/grafite_coremidi_synth 0 30 0.1 1 saw lp 1000 0.707 --voices=16 --mod=all --profile
```

Release all keys and pedal several seconds before the end. Inspect final
idle/active/releasing, pressed, sustain, pending_stolen, remaining_voice,
peak_active, peak_occupied, steals and Note Off counters. An active slot
with pressed=0 may be sustain-held. An unmatched Note Off is not in itself
a lost event (e.g. after CC120/123). Profiling includes adapter, event
ingress and meter, not backend work; opt-in wall time comparison against
actual frame count / sample rate. Quantiles use retained prefix, all other
timing totals cover all blocks. If retained < blocks, quantiles are not
whole-run. over_budget is not an actual deadline miss count. Profiling adds
clock and storage overhead; do not infer physical MIDI latency.

## Native smoothing and mix comparison

Native synth examples default to 5 ms of scalar/legato velocity smoothing.
Append --smooth-ms=0 for the previous immediate behavior. Polyphonic
examples retain capacity normalization by default; --mix=sqrt and
--mix=unity choose fixed alternative divisors. Start with low gain
when testing these policies; coherent voice sums can exceed unity.
The options apply to both CoreMIDI and ALSA synths.

## Native voice stealing transition

Polyphonic native examples default to a 3 ms last-sample blend. Compare
--steal-ms=0 and --steal-ms=3 with --voices=2, deliberately exceeding
capacity. --voices=1 also exercises the polyphonic allocator; omitting
--voices selects the separate monophonic legato controller.
Release every key and pedal well before the test ends. Inspect
steals, steal_transitions, pending_transitions, final idle/debt and
processing load. The number of transitions need not equal steals
when several assignments occur at one sample.

Offline Release A/B (same scalar smoothing, capacity and workload):
grafite_polyphony_benchmark 1000 512 48000 0
grafite_polyphony_benchmark 1000 512 48000 3
The optional last argument is integer milliseconds in [0,100].
The CSV appends steal_ms and steal_transitions. Do not equate offline
throughput with native hardware deadlines.

## Native waveform overlap

Opt in with --reserve=4 --overlap-ms=10. A positive --steal-ms
(default 3) is required for the fallback; reserve zero retains the
previous sample-blend mode, or --steal-ms=0 selects hard stealing.
Compare --voices=1 --reserve=0 and --voices=1 --reserve=1; play
overlapping notes deliberately. Then try --voices=2 --reserve=1,
rapid repeated steals, sustain and release. Counters:
overlap_transitions, overlap_fallbacks, peak_tails, active_tails and
pending_transitions. At natural stop the last two must be zero.

The benchmark accepts optional RESERVE and OVERLAP_MS after STEAL_MS:
grafite_polyphony_benchmark 1000 512 48000 3 0 10
grafite_polyphony_benchmark 1000 512 48000 3 4 10
For a stress case with frequent reserve saturation:
grafite_polyphony_benchmark 1000 128 48000 3 1 10
Each produces the same voice/preset/workload matrix with additional
CSV columns. Compare reserve versus no reserve with otherwise equal
settings; peak tails and fallback counts reveal actual workload.
Watch peaks, use a conservative master gain, and do not infer native
deadline compliance from offline processing alone.

## State publication

Before compiling a graph, call poly.enable_state_publication().
On a single application/consumer thread, call poly.read_state().
The returned pointer remains valid until that consumer's next
read; copy the payload on that thread to retain it. Do not read
the live allocator, parameters or graph state concurrently. Enable
only before prepare, and stop processing/reader before teardown.
The latest-value mailbox may skip frames; use sequence and frame_end
for freshness, not as a reliable event log.

Native polyphonic synths accept --state to enable and display
snapshots at about 10 Hz while audio is running. For example:
grafite_coremidi_synth 0 30 0.1 1 sine --voices=2 --reserve=1 --state
Use rapid overlapping notes and sustain, then release all keys.
Check frame_end and sequence advance, active/releasing/notes and
tail counts remain coherent; final stopped diagnostics still apply.

## MIDI CC and application control

Polyphonic native examples accept --cc-map and --control-demo.
Both imply --state; neither changes the default behavior when absent.
--cc-map installs the following example bindings when the parameter
exists (not a universal MIDI standard):
7 master gain 0..initial CLI gain (skip if zero);
74 cutoff 20..10000 Hz logarithmic; 71 Q 0.1..10 logarithmic;
73 attack, 75 decay, 72 release 0..1 s; 70 sustain 0..1;
76 vibrato rate 0..20 Hz; 77 vibrato depth 0..0.1.
CC1, CC64 and channel-mode semantics remain unchanged.
Move an assigned knob while holding notes and observe mapped_cc and
parameter target values in the state output. Without suitable
hardware use --control-demo; gain alternates between a quarter
and all of initial CLI gain, cutoff (if enabled) 300/3000 Hz.
Use either source alone for comparison; when both are enabled, the
demo will overwrite targets on its next update. Equal-offset external
parameter events take precedence over MIDI CC events.

Example:
grafite_coremidi_synth 0 30 0.1 1 saw lp 1000 0.707 --voices=16 --reserve=4 --mix=sqrt --control-demo --profile
The control demo requires control_accepted > 0, accepted == delivered,
no rejections, late events or drops for success. Adjustments are
reported separately. No MIDI knob is required for this test.

## Runtime Host and native session lifecycle

The native synths now use RuntimeHost and RuntimeSession<Driver>.
Build a prepared ExecutionDomain with qualified bus addresses,
bind event queues before first start, then construct the selected
driver on the control thread, borrowing host.processor() (possibly
through a metering/profiling decorator). Start via session.start().
Create native MIDI producers only after a clock anchor is published;
stop them before session.stop() (CoreAudio) or session.wait() (finite
ALSA). Inspect native diagnostics and host.stopped_frame_position()
only after processing quiesces. For a second run destroy old native
resources, stop producers, reset the host and create a fresh session.
Do not access the live domain/diagnostic buffers from a GUI.

Run the new hardware-independent test in Debug and Release:
ctest --test-dir build -R '^runtime_host

The optional final control argument to connect_polyphonic_voice is a
GraphEventInputId, distinct from MIDI. Connect EventIngress to this bus
and submit ParameterEvent::make(0, id, value) with the absolute target
frame. Graph metadata lists only enabled controls and their ranges.
For example, cutoff ID 10 is Hz, Q ID 11 is a ratio. Master gain ID 1
is 0..1, divided by pool capacity. An explicit Engine reset restores
defaults; MIDI CC120/121/123 preserve patch settings. Direct value inspection is processing-owner/stopped only; live clients
use snapshots. Native --cc-map and --control-demo are available.
Run shared_voice_parameters and dynamic_synthesis_parameters CTests for
exact sample and lifecycle checks. ADSR IDs 30..33 (seconds/ratio),
depth IDs 40..42 (ratio/ratio/Hz); see ARCHITECTURE.md 5.9.14.
Durations take effect on stage entry; sustain remains a step.
Modulation depth may use opt-in parameter smoothing. The full graph exposes 13 parameter descriptors.

## Native loopback benchmark sweeps

From the repository root, after building the intended revision, run:

```sh
python3 develop/loopback_sweep.py --backend coreaudio \
    --targets 1200 960 720 480
```

The Python 3.8+ standard-library runner creates a unique directory under
develop/output/loopback (ignored by Git). Only the summary.txt path is
printed to the terminal; the summary contains exact commands, Git HEAD,
working-tree status, host, selected diagnostics and per-run exit codes.
Each invocation of the native executable has a complete separate log.
The runner stops at the first failure by default; --repeat N repeats
each target, and --continue-on-failure explicitly disables fail-fast.
It returns nonzero on any failed run. --output-dir overrides the root
of the report directory. --build-dir selects an existing build; default
build for CoreAudio and build-gcc10 for ALSA. The script does not build
or verify that a binary corresponds to the recorded Git revision.

ALSA example (only on supported hardware):

```sh
python3 develop/loopback_sweep.py --backend alsa \
    --targets 9600 4800 --pcm-period 512 --pcm-buffer 2048
```

Use --help for additional arguments. The runner is multigraph,
adaptive by default (--fixed disables adaptation), with low gain 0.1.
Use headphones and low output volume. A target sweep is not a direct
latency measurement. Run the runner's hardware-independent tests with:

```sh
python3 -m unittest discover -s develop/tests
```

## Code conventions

- C++20, CMake, portable core, explicit platform isolation.
- Match surrounding source layout: four-space indentation, snake_case
  methods/variables, PascalCase types, lower-case snake_case filenames,
  include guards and existing namespaces (grafite, grafite::io,
  grafite::event as appropriate).
- Use English code comments and documentation, Doxygen-style public
  API comments, existing copyright/project header and SPDX
  LGPL-3.0-or-later for new C++ source files.
- Prefer explicit ownership (RAII, move-only owning objects, non-owning
  buffer views) and typed identifiers. Document lifetime, preconditions,
  thread context, allocation and exception contracts.
- Keep real-time paths allocation-free, non-blocking and noexcept;
  perform potentially failing setup on the control side. Avoid hidden
  I/O, logging, structural lookups or unsafe concurrent state access.
- Preserve variable-block and zero-frame semantics. Do not introduce
  unnecessary intermediate buffering or fixed channel assumptions in
  the portable DSP core.
- Add focused deterministic tests for behavior, boundary conditions and
  regressions. Use the existing test organization and CTest naming
  patterns; introduce tooling/dependencies only with justification.

The existing project is predominantly header-only (grafite_core is an
INTERFACE CMake target). Do not reorganize into compiled libraries as part
of an unrelated increment. Existing empty source/backend directories are
scaffolding, not functioning backends.

## Documentation maintenance

README.md is the public entry point and brief status overview.
ARCHITECTURE.md defines durable contracts and distinguishes current from
future behavior. ROADMAP.md describes priorities. This file describes how
to work. STATUS.md is the rolling handover and validation checkpoint.
Avoid duplicated detailed architecture; link to the authoritative file.
Use ordinary English Markdown with relative repository links.
 --output-on-failure
Existing full suites and native commands remain the regression gate.
Check legacy mono and full polyphonic control-demo runs, final idle,
no invalid/nonfinite samples and control queue delivery; no special
runtime command-line options were introduced. ALSA finite playback
and trace paths retain the previous acceptance checks.

## Initial grafited service

Build with GRAFITE_BUILD_DAEMON=ON (default); native backends
remain optional. grafited --help lists the compiled backends.
No hardware required for these checks:

```sh
./build-release/grafited --self-test
./build-release/grafited --backend=null --seconds=2 --demo --state
./build-release/grafited --backend=null --state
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
./build-release/grafited --backend=coreaudio --seconds=2 --demo --state
./build-release/grafited --list-midi --backend=coreaudio
./build-release/grafited --backend=coreaudio --midi=0 --state --cc-map
```

Choose the actual source index from enumeration. Play notes and
release keys; Ctrl-C to stop. Repeat startup/shutdown. No external
MIDI required for demo. ALSA equivalents use --backend=alsa
and optional --pcm=NAME. Do not select ALSA null for live service;
use explicit --backend=null. Linux continuous mode is exercised
by the alsa_playback CTest against the null PCM. Native device
selection, XRUN and MIDI diagnostics are not a full hardware test.

## Local HTTP control v1

Run with a random token in the environment:
```sh
export GRAFITED_TOKEN=$(openssl rand -hex 32)
./build-release/grafited --backend=null --listen=8765 --state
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
curl -fsS -X POST -H "Authorization: Bearer $GRAFITED_TOKEN" "$BASE/shutdown"
```
202 means queued, not applied. Poll state after scheduling lead.
Use native backend for audio. With --midi=INDEX, virtual MIDI/panic
returns 409 but parameter control works. Demo rejects both writes.
Do not expose the prototype via forwarding or a reverse proxy.
Do not commit the credential.

Automated integration (ephemeral port, random token):
```sh
python3 tests/runtime/grafited_http.py ./build-release/grafited
```
CTest grafited_local_http is registered when Python3 is available.
Checks separate connections, auth, Host/Origin, schema, state,
parameter validation, note lifecycle, panic, ownership conflicts,
slow-peer deadline and shutdown. See ARCHITECTURE.md 6.6.

## First web frontend

Build grafited normally; HTML/CSS/JS are embedded during CMake
configuration and rebuilt when changed. No npm, Node.js or
additional service required at runtime.

```sh
export GRAFITED_TOKEN=$(openssl rand -hex 32)
echo "$GRAFITED_TOKEN"
./build-release/grafited --backend=coreaudio --listen=8765 --voices=16 --reserve=4
```

Open http://127.0.0.1:8765/ in a browser and enter the token.
Use the exact host, not localhost. Null backend permits silent
UI tests. ALSA uses --backend=alsa. With --midi=INDEX, physical
MIDI owns notes while UI parameters remain writable. With
--demo the UI is read-only. Verify sliders (including ends),
live voice counts, mouse/touch and computer key note release,
chords, blur/cancel, all sound off, and reconnection after
stopping/restarting the service. Close the page only after
releasing virtual notes; if a connection is interrupted, reconnect
and use All sound off if needed. Multiple browser tabs share
the same virtual source; no independent note ownership.
Observe native stopped diagnostics after Ctrl-C. Never expose
this prototype to other hosts. See ARCHITECTURE.md 6.7.

Run the existing HTTP integration script for asset/route/security
regression. Actual browser rendering and interactive usability
are manual checks; they are not covered by the Python test.

### Restart and MIDI troubleshooting

If --listen=8765 fails with Address already in use, inspect
`lsof -nP -iTCP:8765 -sTCP:LISTEN` and `pgrep -fl grafited`.
Closing the browser does not stop the daemon; Ctrl-C or the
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

The HTTP test now restarts on the same assigned port and checks
that concurrent listeners fail.

### Fixed multigraph hosting

```sh
./build-release/grafited --self-test-multigraph
./build-release/grafited --backend=coreaudio --listen=8765 --instruments=2 --voices=8 --reserve=2 --state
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
The current browser controls instrument 1 only. --instruments=1
retains the original signal path. No clipping guarantee; keep
gain conservative. Do not combine N>1 with --demo or omit --listen.
The integration script covers null-backend multigraph isolation,
and CTest runs the deterministic mixer self-test.

## Shared instrument parameters

The optional final control argument to connect_polyphonic_voice is a
GraphEventInputId, distinct from MIDI. Connect EventIngress to this bus
and submit ParameterEvent::make(0, id, value) with the absolute target
frame. Graph metadata lists only enabled controls and their ranges.
For example, cutoff ID 10 is Hz, Q ID 11 is a ratio. Master gain ID 1
is 0..1, divided by pool capacity. An explicit Engine reset restores
defaults; MIDI CC120/121/123 preserve patch settings. Current values are
processing-owner/stopped inspection only. No live CLI/GUI mapping yet.
Run shared_voice_parameters and dynamic_synthesis_parameters CTests for
exact sample and lifecycle checks. ADSR IDs 30..33 (seconds/ratio),
depth IDs 40..42 (ratio/ratio/Hz); see ARCHITECTURE.md 5.9.14.
Durations take effect on stage entry. Depth and sustain updates are
steps, not smoothed. The full graph exposes 13 parameter descriptors.

## Native loopback benchmark sweeps

From the repository root, after building the intended revision, run:

```sh
python3 develop/loopback_sweep.py --backend coreaudio \
    --targets 1200 960 720 480
```

The Python 3.8+ standard-library runner creates a unique directory under
develop/output/loopback (ignored by Git). Only the summary.txt path is
printed to the terminal; the summary contains exact commands, Git HEAD,
working-tree status, host, selected diagnostics and per-run exit codes.
Each invocation of the native executable has a complete separate log.
The runner stops at the first failure by default; --repeat N repeats
each target, and --continue-on-failure explicitly disables fail-fast.
It returns nonzero on any failed run. --output-dir overrides the root
of the report directory. --build-dir selects an existing build; default
build for CoreAudio and build-gcc10 for ALSA. The script does not build
or verify that a binary corresponds to the recorded Git revision.

ALSA example (only on supported hardware):

```sh
python3 develop/loopback_sweep.py --backend alsa \
    --targets 9600 4800 --pcm-period 512 --pcm-buffer 2048
```

Use --help for additional arguments. The runner is multigraph,
adaptive by default (--fixed disables adaptation), with low gain 0.1.
Use headphones and low output volume. A target sweep is not a direct
latency measurement. Run the runner's hardware-independent tests with:

```sh
python3 -m unittest discover -s develop/tests
```

## Code conventions

- C++20, CMake, portable core, explicit platform isolation.
- Match surrounding source layout: four-space indentation, snake_case
  methods/variables, PascalCase types, lower-case snake_case filenames,
  include guards and existing namespaces (grafite, grafite::io,
  grafite::event as appropriate).
- Use English code comments and documentation, Doxygen-style public
  API comments, existing copyright/project header and SPDX
  LGPL-3.0-or-later for new C++ source files.
- Prefer explicit ownership (RAII, move-only owning objects, non-owning
  buffer views) and typed identifiers. Document lifetime, preconditions,
  thread context, allocation and exception contracts.
- Keep real-time paths allocation-free, non-blocking and noexcept;
  perform potentially failing setup on the control side. Avoid hidden
  I/O, logging, structural lookups or unsafe concurrent state access.
- Preserve variable-block and zero-frame semantics. Do not introduce
  unnecessary intermediate buffering or fixed channel assumptions in
  the portable DSP core.
- Add focused deterministic tests for behavior, boundary conditions and
  regressions. Use the existing test organization and CTest naming
  patterns; introduce tooling/dependencies only with justification.

The existing project is predominantly header-only (grafite_core is an
INTERFACE CMake target). Do not reorganize into compiled libraries as part
of an unrelated increment. Existing empty source/backend directories are
scaffolding, not functioning backends.

## Documentation maintenance

README.md is the public entry point and brief status overview.
ARCHITECTURE.md defines durable contracts and distinguishes current from
future behavior. ROADMAP.md describes priorities. This file describes how
to work. STATUS.md is the rolling handover and validation checkpoint.
Avoid duplicated detailed architecture; link to the authoritative file.
Use ordinary English Markdown with relative repository links.
