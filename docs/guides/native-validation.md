# Native audio/MIDI validation and benchmarks

[Development](../DEVELOPMENT.md) · [Backend contracts](../architecture/backends.md)
· [DSP contracts](../architecture/dsp.md)

Use actual enumerated device indices and low output volume/headphones.
Software tests are not hardware acceptance. Record exact configuration
and stopped diagnostics; profiling measures nominal DSP wall time,
not physical latency or certified hardware deadlines.

## CoreAudio and connected loopback

```sh
./build/grafite_coreaudio_probe
./build/grafite_coreaudio_sine
./build/grafite_coreaudio_engine_loopback --monitor --drift --duration 30 --window 10
./build/grafite_coreaudio_engine_loopback --multigraph --monitor --drift --duration 30 --window 10
```

The probe checks AudioUnit availability. The sine example plays a quiet
440 Hz stereo tone for approximately three seconds. Lower speaker volume
before running it. The loopback exercises live input, drift compensation and DSP output.
Use headphones or low volume to avoid feedback. The engine loopback
accepts --gain (0..1, default 0.02) and reports output RMS and peak.
Use headphones when increasing the gain. Hardware audio execution
is not exercised by CI.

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
./build/grafite_alsa_midi_input --list
./build/grafite_alsa_midi_input 0 15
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
./build-release/grafite_alsa_midi_synth --list
./build-release/grafite_alsa_midi_synth 0 30 0.1 1 sine --profile
./build-release/grafite_alsa_midi_synth 0 30 0.1 1 sine --voices=2 --profile
./build-release/grafite_alsa_midi_synth 0 30 0.1 1 saw lp 1200 0.707 --mod=all --voices=16 --profile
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

## Native monophonic synthesis (macOS)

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

Use a separate Release build for performance; test both Debug and Release with always-active regression checks.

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

Run the hardware-independent test in Debug and Release:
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
depth IDs 40..42 (ratio/ratio/Hz); see the [DSP contract](../architecture/dsp.md).
Durations take effect on stage entry; sustain remains a step.
Modulation depth may use opt-in parameter smoothing. The full graph exposes 13 parameter descriptors.


Existing full suites and native commands remain the regression gate.
Check legacy mono and full polyphonic control-demo runs, final idle,
no invalid/nonfinite samples and control queue delivery; use the existing runtime command-line options. ALSA finite playback
and trace paths retain the previous acceptance checks.

## Native loopback benchmark sweeps

From the repository root, after building the intended revision, run:

```sh
python3 tools/loopback_sweep.py --backend coreaudio --build-dir build \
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
of the report directory. --build-dir selects an existing build. Pass it
explicitly: use build for Debug or build-release for Release on either
platform. The runner retains historical defaults (build for CoreAudio,
build-gcc10 for ALSA) for compatibility. The script does not build
or verify that a binary corresponds to the recorded Git revision.

ALSA example (only on supported hardware):

```sh
python3 tools/loopback_sweep.py --backend alsa --build-dir build \
    --targets 9600 4800 --pcm-period 512 --pcm-buffer 2048
```

Use --help for additional arguments. The runner is multigraph,
adaptive by default (--fixed disables adaptation), with low gain 0.1.
Use headphones and low output volume. A target sweep is not a direct
latency measurement. Run the runner's hardware-independent tests with:

```sh
python3 -m unittest discover -s tools/tests
```
