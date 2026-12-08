# Development workflow and conventions

Updated: 2026-12-07.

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

## Review-driven consolidation (5.10.C)

Follow ROADMAP.md and the dated review assessment for C1–C5. For C1,
inventory assert-based tests, introduce always-active checks that
evaluate each operand once, and migrate side-effecting assertions.
Do not globally undefine NDEBUG in Release: library Release semantics
must be tested as shipped. Keep test tooling internal; configure
sanitizers and warnings on project-owned targets, not imposed on
external consumers. Keep CMake 3.16, C++20 and existing GCC 10
compatibility; feature-detect optional compiler-specific instrumentation.
ASan/UBSan, TSan and RTSan require separate appropriate configurations.
Sanitizer success is not a guarantee of deadline compliance.

### Always-active C++ test checks

Use tests/support/check.hpp in C++ test translation units.
GRAFITE_CHECK evaluates its expression once in Debug and Release.
GRAFITE_CHECK_MSG supplies contextual diagnostics.
GRAFITE_CHECK_NEAR(actual, expected, tolerance) uses a finite,
nonnegative absolute tolerance and rejects NaN and infinity.
Each argument is evaluated once; argument evaluation order is not
specified. Keep existing comparison semantics when migrating legacy
tests (for example strict inequalities and exact equality). Prefer
explicit setup and mutation statements when they improve readability.
Checks exit with failure rather than throwing catchable exceptions;
they are test-only and must not be used in production processing.
Do not globally undefine NDEBUG.

CTest check_support and check_support_negative validate the facility,
including subprocess exit status and diagnostics. The Release
configuration verifies that NDEBUG is defined. Run CTest in both
Debug and Release. CI covers Linux GCC/Clang and Apple Clang in both
configurations, with Python and Node.js regression steps.

### Optional diagnostic builds (C1b)

All diagnostic options default to OFF. Use separate build directories.
GRAFITE_ENABLE_WARNINGS enables -Wall -Wextra -Wpedantic on GCC/Clang
(or /W4 on MSVC); GRAFITE_WARNINGS_AS_ERRORS adds -Werror or /WX
only when warnings are enabled. Existing warnings are not suppressed.
The C1b ASan/UBSan CI reports warnings without making them fatal.

GRAFITE_ENABLE_ASAN and GRAFITE_ENABLE_UBSAN may be combined.
GRAFITE_ENABLE_TSAN and GRAFITE_ENABLE_RTSAN each require a separate
build. Requested sanitizers must pass compile/link feature detection;
unsupported requests are errors, never silently uninstrumented builds.
RTSan also checks the Clang nonblocking attribute and runtime feature.
All concrete project targets receive private diagnostic flags, not
grafite_core's INTERFACE. For instrumented static backend archives,
the final executable must link the matching runtime; use normal
unsanitized builds for external consumption.

Example (Linux/macOS with supported GCC or Clang):

```sh
cmake -S . -B build-asan \
    -DCMAKE_BUILD_TYPE=Debug \
    -DGRAFITE_ENABLE_WARNINGS=ON \
    -DGRAFITE_ENABLE_ASAN=ON \
    -DGRAFITE_ENABLE_UBSAN=ON
cmake --build build-asan --parallel 4
ctest --test-dir build-asan --output-on-failure
```

For TSan configure build-tsan with GRAFITE_ENABLE_TSAN=ON alone.
CI exercises the portable event_ingress, timed_midi_input,
midi_packet_input, state_publication, shared_voice_parameters and
runtime_host tests. ASan+UBSan CI runs the normal instrumented suite
with ALSA null devices. TSan cannot certify absence of races outside
executed paths; report runtime startup failures rather than treating
them as passing tests.

With a compatible upstream Clang/compiler-rt configure build-rtsan
with GRAFITE_ENABLE_RTSAN=ON alone. The tests realtime_sanitizer and
realtime_sanitizer_negative mark the processing entry point with
[[clang::nonblocking]] and exercise both real graph processing and a
deliberate malloc violation. No production annotation is implied.
See https://clang.llvm.org/docs/RealtimeSanitizer.html.
RTSan is optional and not a mandatory default CI job.

The unsanitized UNIX processing_allocations test replaces global C++
allocation/deallocation operators in its own executable. It checks
interception first, then prepared single-graph and routed fan-in
processing with variable block lengths. It counts only calls on the
measured thread, not direct malloc/free, custom allocators or other
threads. Setup, destruction and test diagnostics are outside the
measured region. Do not equate this with a hard real-time guarantee.

tests/support/signal_metrics.hpp provides offline finite-sample
peak, RMS, DC, maximum absolute error and RMS error. Check nonfinite
counts explicitly: finite statistics exclude invalid samples.
Empty/all-invalid input has zero finite count and zero statistics;
length mismatch in comparisons is rejected. Existing oscillator
checks retain their original tolerances; the helpers add objective
regressions without introducing FFT or third-party dependencies.
Future fuzz harnesses can reuse deterministic fixtures and metrics;
no fuzz campaign is claimed by C1b.

Maintain deterministic offline numerical and event regressions; use
tolerance-based cross-platform DSP checks and exact comparisons only
where justified. Reproduce external findings with focused tests before
claiming resolution. Record source inspection, reviewer-reported
experiments, CI, local software and native hardware validation as
distinct evidence. Do not publish original third-party review texts
or unverified probe sources; the dated assessment is sufficient for
working context. No claim of independent reproduction until performed.

## Audio robustness regression

Run the full Debug and Release suite, including audio_robustness,
output_protection and graph_event_io. Invalid requests must not
advance graph/FIFO state or drain pending events. Check tails and
strided views as well as null pointers and oversized requests.
Use the normal ASan/UBSan and TSan configurations. Read diagnostic
counters after stopping processing. Use the daemon's default output
protection for live playback; --output-protection=off is an explicit
bypass, suitable for controlled testing. The raw peak and nonfinite
statistics remain upstream of protection. Do not equate clipping
with dynamic limiting or absence of unsafe acoustic levels.

## Multi-instrument frontend regression

Run `node tests/runtime/grafited_web.cjs` (Node.js is optional and
development-only). CTest registers it when node/nodejs is found.
Use `grafite_synth --backend=null --instruments=4 --listen=8765 --state`
with GRAFITED_TOKEN set. In the browser, switch while holding a note
and after changing a parameter. Check distinct parameter targets,
voice release on the old resource, scoped panic and the single-
instrument configuration. The null backend does not validate sound,
physical MIDI, device deadlines or latency. Record these separately.

## Module registry regression

The module registry is setup-only. Run
`ctest --test-dir build -R '^module_registry$' --output-on-failure`
in Debug and Release, in addition to the complete regression.
The test covers native and custom factories, typed defaults, invalid
configuration, instance metadata and factory-created graph execution.
No physical audio or MIDI device is required.

## Declarative graph regression

Run `ctest --test-dir build -R '^graph_definition$' --output-on-failure`
in Debug and Release. The test uses in-memory recipes and verifies
numerical audio output, sample-accurate parameter events, event links,
independent graph instances and rejection of invalid definitions.
No hardware, external parser or configuration file is required.

## Declarative domain/runtime regression

Run `ctest --test-dir build -R '^runtime_definition$' --output-on-failure`
in Debug and Release. The test exercises the generic builders with a
deterministic offline driver through RuntimeSession, including qualified
routing, independent queues, ordered buses, reset and invalid recipes.
No audio device, MIDI controller or daemon is needed.

## Declarative grafited hosting regression

The standalone synth self-tests and HTTP integration must pass after
changes to the app-local factory or startup recipe. In Release run
`grafite_synth --self-test`, `grafite_synth --self-test-multigraph` and the
Python HTTP regression using the built executable. The graph_definition
test also covers whole-bus exposure and conflicts. The null backend
does not replace native audio and MIDI checks.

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
discard them automatically. Test checks remain active in Debug and Release. CI builds/tests both
configurations on Ubuntu GCC, Ubuntu Clang and macOS Apple Clang. CoreAudio examples build on macOS only; execution on physical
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
ctest --test-dir build -R '^runtime_host$' --output-on-failure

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


Existing full suites and native commands remain the regression gate.
Check legacy mono and full polyphonic control-demo runs, final idle,
no invalid/nonfinite samples and control queue delivery; no special
runtime command-line options were introduced. ALSA finite playback
and trace paths retain the previous acceptance checks.

## Standalone synth service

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

Run with a random token in the environment:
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
`ctest -R '^grafited_panic$'` covers full queues, scoped/global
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
limit, absolute deadline and shutdown with incomplete peers. See
ARCHITECTURE.md 6.6 and 6.19.
The daemon builds without the examples include directory; shared internal
recipes are in apps/common/synthesis. For a daemon-only build configure
with GRAFITE_BUILD_EXAMPLES=OFF and GRAFITE_BUILD_DAEMON=ON.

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
this prototype to other hosts. See ARCHITECTURE.md 6.7.

Run the existing HTTP integration script for asset/route/security
regression. Actual browser rendering and interactive usability
are manual checks; they are not covered by the Python test.

### Restart and MIDI troubleshooting

If --listen=8765 fails with Address already in use, inspect
`lsof -nP -iTCP:8765 -sTCP:LISTEN` and `pgrep -fl grafite_synth`.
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

## Portable package and external consumption

Standalone builds enable installation by default. Embedded builds
default to only the portable core; explicitly opt into other targets.
Use the same grafite::core target in both modes. The first package
installs portable headers and metadata, not native backend archives or
grafited. Do not treat 0.x exact-version matching as a stable ABI.

```sh
ctest --test-dir build-release --output-on-failure \
    -R '^(installed_consumer|subproject_consumer)$'
```

These tests configure separate projects and execute a sample-accurate
gain/event regression. The install test stages and relocates its
prefix inside the build directory (no sudo or system install).
For manual install, follow the README. Keep install directory settings
relative for relocatable packages. Test names remain stable even where
simple declarations share grafite_add_core_test.

## Native loopback benchmark sweeps

From the repository root, after building the intended revision, run:

```sh
python3 tools/loopback_sweep.py --backend coreaudio \
    --targets 1200 960 720 480
```

The Python 3.8+ standard-library runner creates a unique directory under
tools/output/loopback (ignored by Git). Only the summary.txt path is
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
python3 tools/loopback_sweep.py --backend alsa \
    --targets 9600 4800 --pcm-period 512 --pcm-buffer 2048
```

Use --help for additional arguments. The runner is multigraph,
adaptive by default (--fixed disables adaptation), with low gain 0.1.
Use headphones and low output volume. A target sweep is not a direct
latency measurement. Run the runner's hardware-independent tests with:

```sh
python3 -m unittest discover -s tools/tests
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
of an unrelated increment. The comment-only backend/core scaffolding
was removed in C5; actual compatibility shims remain.

## Typed session definitions

Include grafite/session/session_definition.hpp and register the module
factories and their semantic contracts explicitly. For the built-ins
use dsp::register_builtin_modules and session::register_builtin_contracts
with separate application-owned registries. See
tests/session/test_session_definition.cpp for complete construction,
validation and actual sample-accurate rendering without a daemon.
Run ctest -R '^session_definition$' in Debug and Release. The installed
portable headers remain available through grafite::core.

For normal grafite_synth WebUI use omit --state so the startup token remains
easy to copy. Never store a token in a session or commit it to Git.
Private token-file support is a later control-plane usability task.

## Session JSON and file I/O

See SESSION_FORMAT.md for format conventions and the sample session.
Use session::serialize_session / deserialize_session for in-memory
configuration and session::save_session / load_session for files.
Prefer deserialize_session(text, registry) and load_session(path,
registry) for user-edited input; registry-free decoding preserves
the lexical variant and direct C++ APIs retain exact type checking.
Run ctest -R '^session_(definition|serialization)$' in Debug and
Release, plus both portable consumer tests. JSON parsing is bounded;
semantic validation remains an explicit SessionBuilder operation.
Do not parse or build an untrusted graph without application resource
limits, and never call file I/O from the processing thread.

## Presets and initial parameter targets

Use session::capture_applied_state after stopping all processing and
event producers, or supply a coherent controller/published snapshot
to make_preset. Never use requested targets as if they were applied.
with_preset validates a private definition overlay; build a fresh
runtime for recall. See SESSION_FORMAT.md and tests/session/test_preset.cpp.
Run ctest -R '^session_(definition|serialization|preset)$' plus the
portable consumer tests. No native device is required for 6c.

## Generic daemon sessions

Run grafited --backend=null --session=examples/session/monophonic.session.json
--seconds=1 for a device-free smoke check. For interactive native
playback and symbolic HTTP routes see GRAFITED_SESSION.md. The external
client regression is grafited_session_http. Do not mix --session with
legacy instrument or physical MIDI flags. The full WebUI is now
launched through grafite_synth; all previous
synth options remain there. Historical test names are retained.

## Independent application builds

GRAFITE_BUILD_DAEMON and GRAFITE_BUILD_SYNTH are independent options,
both enabled in standalone builds and disabled in subproject defaults.
Set both OFF for core-only packaging. grafited requires --session;
grafite_synth retains the previous synth flags, WebUI and self-tests.
Use the same environment token and port as before. The standalone
synth is an independent standalone reference, not required to become
a daemon client. See GRAFITED_SESSION.md for sessionctl and ROADMAP.md
for 6e2/6e3.

## Extension development

Follow EXTENSION_ARCHITECTURE.md for ownership, dependency boundaries,
provider registration, typed composition, and client/plugin contracts.
New application clients must not access mutable DSP state or become
additional SPSC producers. Plugin experiments must use trusted code,
preserve setup/processing ownership and pass external-consumer,
numerical, allocation and lifetime regressions before ABI freeze.
Do not implement dynamic graph replacement as an incidental plugin
loading feature. Keep platform loaders and client transports optional.
Check the current acceptance gate in STATUS.md before functional work.

## Documentation maintenance

README.md is the public entry point and brief status overview.
ARCHITECTURE.md defines durable contracts and distinguishes current from
future behavior. ROADMAP.md describes priorities. This file describes how
to work. STATUS.md is the rolling handover and validation checkpoint.
Avoid duplicated detailed architecture; link to the authoritative file.
Use ordinary English Markdown with relative repository links.
Preserve older validation evidence in docs/history; STATUS.md is the
current handover. Historical commands may refer to pre-C5 paths.

## Coordinated provider registration (E2a)

Use session::ModuleCatalog in session-aware hosts. Register the built-in
provider through session::register_builtin_provider; source-linked
providers submit a batch of ModuleRegistration values. Keep registry
and contracts available as const setup-side references; do not retain
builders across successful catalog mutations. Low-level independent
registry/contract APIs remain supported. Run module_catalog, existing
session tests and both external consumer tests in Debug and Release.
No device or acoustic verification is required for this increment.

## Declarative composite sessions (E2b1)

Run session_composition in Debug and Release, in addition to the complete
suite. It checks out-of-order nested templates, sample-accurate control,
independent instances, applied target capture, JSON round-trip, limits,
cycle/identity/version rejection and construction after catalog teardown.
No native hardware is required. E2b2 will reuse the typed graph recipes
for the existing polyphonic node and extend expansion accounting.

## Declarative voice sessions (E2b2)

Run session_voice_composition in both build modes. It checks JSON,
voice/reserve bounds, structural expansion, required voice outputs,
shared parameter schema, sample-timed MIDI and parameter events,
silence outside note lifetimes, stopped target capture and catalog
lifetime. No native hardware required. Local validation is macOS only
until the maintainer regains access to Linux; Linux CI remains required.

## E2b closing checks

The public examples/session/polyphonic.session.json fixture is exercised
by grafited_polyphonic_session_smoke and grafited_polyphonic_session_http.
The generic HTTP test runs both mono and poly examples with an independent
monitor graph, sends notes, changes a symbolic parameter, checks rendered
peak and applied-state persistence, and reloads the saved session. The
ordinary composition regression also rejects unused cyclic templates.
Expected CTest counts after this review: 85 macOS / 91 ALSA Linux
(with daemon, synth, Python and Node enabled). Native hardware is not
required for these checks.

## E2c1 explicit control capability regression

Existing session_definition, session_composition and
session_voice_composition tests check configured receiver metadata,
unclassified provider event routing, mixed capabilities, descriptor
mismatch rejection, nested MIDI and parameter capabilities, fan-out
and unconnected boundaries, and composite factory capability changes.
The generic daemon mono/poly HTTP tests check explicit capability
discovery, rejection of MIDI on a misleadingly named unexposed parameter
input and an orphan input, and successful existing note/control
operations and persistence. No added CTest entries: expected 85 macOS /
91 ALSA Linux. Local Debug and Release, Python, Node and eight-job CI
are required before E2c2. Native hardware is not required.

## E2c2a exclusive source ownership regression

The session_sources test inspects native and service adapter ownership
without opening devices, then simulates native MIDI and service parameter
submission on distinct queues against an explicit processing clock and
checks delivered events and nonzero DSP output. Generic daemon HTTP
tests verify source metadata and reject invalid CLI bindings before
native enumeration. Expected
CTest counts: 86 macOS / 92 ALSA Linux. Native device operation and
shutdown diagnostics require separate physical acceptance; CI is not a
hardware test. No concurrent producer access is introduced.

## E2c2b shared ingress regression

The event_ingress test now covers timestamp/FIFO/source tie ordering,
late events, block-end retention, combined overflow, source limits,
reset and simultaneous independent producer threads. session_sources
exercises shared native and virtual adapters offline; generic HTTP tests
reject incompatible source plans before opening devices. Counts remain
86 macOS / 92 ALSA Linux. Native multi-source tests and performance
measurements are separate; bounded operation is not a deadline claim.
