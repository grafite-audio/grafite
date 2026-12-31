# Development checkpoint

Updated: 2026-12-31. Single rolling acceptance record. See
[ROADMAP](ROADMAP.md) for next work, [index](INDEX.md) for current
contracts and [closeout archive](history/2026-12-08-e2c4-closeout/MANIFEST.md)
for detailed E2c1–E2c4 evidence.

| Item | Value |
| --- | --- |
| Repository | grafite-audio/grafite |
| Validated software baseline | E4e.3 `26447b8` (`14da1ed` docs checkpoint); maintainer confirms full local gate, all eight jobs successful for software commit |
| main | E3g accepted; maintainer authorized fast-forward to this documentation checkpoint on 2026-12-13 |
| Latest complete successful software CI | E4e.3 `26447b8`, [52133222643](https://github.com/grafite-audio/grafite/actions/runs/52133222643), all eight jobs successful |
| Closing software CI | [48153552269](https://github.com/grafite-audio/grafite/actions/runs/48153552269), 7/8 successful; macOS Release cancelled; superseded by complete closeout CI |
| Branch policy | Ordinary increments directly on develop; main only by explicit authorization |
| Current gate | Independent polyphonic subtractive engine candidate; maintainer local gate and candidate CI pending |
| Next milestone | Polyphonic application integration after engine acceptance; E4f, consolidated E4d native gate and practical UI/native reviews remain separate |

## Corda C12 integration (independent of the subtractive gate)

Baseline 6ccb30d with grafite-corda b9752a6. The optional
[daemon provider](GRAFITED_SESSION.md#optional-corda-instrument)
binds trusted banks before session load. Prepared recovery monitors
direct Corda MIDI ingress. The default build rejects --corda-bank.

Local macOS checks on 2026-12-31 passed in default Debug and Corda
Release. Each CTest run passed 129 tests and skipped the optional wheel.
The wheel build, relocated installation and daemon test then passed
separately for both binaries with the local Python 3.14 wheel package
on PYTHONPATH. Nine tools tests and both Node suites passed. Source
tests simulate a missing native release and merged drain saturation.
Corda additionally exercised HTTP v2 and raw stereo capture on null
audio. No physical MIDI or audio device, browser session or hosted CI
was verified here. Next test Axiom 49 and CoreAudio with the Corda
keyboard trial. Keep the existing application gate separate.

## E3 follow-up and E4a.1

On 2026-12-14 main and develop were verified identical at `cdc3979`.
Closing CI 49171346852 succeeded in all eight jobs after rerunning the
Linux Clang Debug APT failure and macOS Release multi_client_demo
failure. The maintainer subsequently reported ALL CHECKS PASSED for
ten consecutive independent macOS Release demo runs. The first
failed CI job 151262638299 shows a failed read-only status request
during restore_effect after the fourth gain command was queued.
The underlying socket error and execution of that command are not
established. E3 is accepted; the intermittent transport failure
remains a diagnostic watch item. The example controller now prints
the chained exception; no retry or timeout policy change.

The maintainer approved E4 with Minimoog Model D functional coverage
as the minimum instrument target (not circuit emulation). E4a.1
adds a three-oscillator declarative SVF instrument and offline
regression plus daemon smoke test. No DSP core, SDK or protocol
changes. The maintainer reported ALL CHECKS PASSED at `060f78d`.
CI [49393806909](https://github.com/grafite-audio/grafite/actions/runs/49393806909)
was verified successful in all eight jobs. E4a.1 is accepted.
The mono output and native playback remain unvalidated; no hardware
or latency claim. See ROADMAP and the instrument README for scope.

## E4a.2 numerical characterization (accepted)

Additional offline checks use the shipped instrument definition and
replace only its mono output binding with a test tap. No production
graph or DSP implementation change. The tests characterize actual
oscillator fundamental frequency, pitch bend and last-note priority,
independent scheduled tuning and smoothing, pedal and kill behavior,
both ADSR contours and filter modulation, and SVF steady-state gain
against the bilinear-transform response. A coherent sine stress patch
checks conservative master gain and demonstrates that unrestricted
generic parameter ranges can exceed unity. This is intentionally a
raw signal test, not a limiter test or an exhaustive stability proof.
The ordinary and ASan+UBSan CI inventories now require E4 regressions.
The maintainer reported ALL CHECKS PASSED at `ffac086` on 2026-12-14.
CI [49397472009](https://github.com/grafite-audio/grafite/actions/runs/49397472009)
initially completed with seven successful jobs and macOS Release
cancelled without steps or retrievable logs. The single missing job
was rerun on 2026-12-15 (job 152878673132). The workflow was then
verified completed successfully with all eight jobs on the exact
commit `ffac086ec66efa068782546dda8ec4f5a16d58b1`. E4a.2 is accepted.
The original Linux GCC Release log confirms 111 CTest tests passed;
no verbose characterization values or native hardware evidence have
been acquired. The cause of the original cancellation is not established.

## E4b.1 independent controller (accepted for develop)

Independent Python application uses only the public Client SDK and
stdlib. All eighteen scalar controls have instrument-level bounds;
identity/resources are checked before lazy stream registration. Typed
receipts and per-page state preserve admission/publication semantics.
Virtual MIDI follows discovered ownership; shared kill and host mute
are explicit, not cleanup. No implicit retry, reopen, shutdown, or
DSP/daemon/SDK changes. Unit tests cover mappings, bounds, discovery,
MIDI, state and uncertain lifecycle. Real-daemon numerical verification
remains E4b.2. The new controller regression is mandatory in ordinary
and ASan+UBSan CI; expected macOS CTest inventory is 106. The maintainer
reported ALL CHECKS PASSED at `e5b2c051` (local gate passed
on 2026-12-15). CI [49642594356](https://github.com/grafite-audio/grafite/actions/runs/49642594356)
initially completed with seven successful jobs and macOS Release
cancelled before any recorded step, with no retrievable log. A targeted
rerun (job 152904168691) was also cancelled.
The maintainer explicitly agreed to proceed with ordinary development
on the complete local gate and seven successful CI jobs, including both
sanitizer jobs. Missing hosted evidence is not a pass; E4b.1 is accepted
for develop, not a fully green CI baseline. Keep the full matrix and
recheck outstanding results; actual regressions block further work.
No assistant build or native test claimed.

## E4b.2 real-daemon numerical evidence (local)

The regression starts an isolated null-backend daemon with the unchanged
shipped session. A copied independent SDK and controller set all eighteen
scalar targets, schedule musical events at explicit processing frames,
verify typed receipts and per-page applied observations, then close the
stream without stopping the daemon. The harness stops its own daemon
explicitly and verifies raw capture metadata, exact event count, no late
or dropped events, finite bounded samples, stable pitch and RMS ratios,
filter attenuation, sustain, release and sample-exact CC120 silence.
No new DSP/daemon/SDK code. CTest and ordinary/ASan+UBSan CI require the
new regression (107 expected macOS CTest tests). Numerical thresholds
are acceptance criteria. Maintainer reported ALL CHECKS PASSED on
2026-12-15 at `21fd8c54`; detailed local metrics were not supplied.
CI [49646148007](https://github.com/grafite-audio/grafite/actions/runs/49646148007)
completed all six Linux jobs successfully (including sanitizers).
macOS Debug was cancelled before steps; macOS Release job 152906061728
failed two of 107 tests (one optional wheel test skipped). The new
subtractive regression hit its 50 s overall deadline awaiting processing
frame 608864 in the released phase. The multi-client demo failed a GET
status with ConnectionResetError (Darwin errno 54) while reading the HTTP
response. No raw DSP numerical mismatch was reported. Neither failure
has an established root cause. The missing-runner exception does not
apply to observed execution failures. Native playback remains E4c.

## E4b.3 stabilization and timing follow-up

The E4 review found no need for a core refactor. The diagnostic increment
adds bounded status/phase timing history and HTTP counter observations to
both independent integration tests, enables existing daemon state logs,
and collects final service counters by gracefully stopping only the
owned test child on failure. Failure reports retain the original exception
and optional local JSON evidence. No transport retry, timeout increase,
DSP/SDK change, or relaxed numerical acceptance in the diagnostic commit.
The maintainer reported ALL CHECKS PASSED and ALL STABILITY CHECKS PASSED
at `e308386d` on 2026-12-15 (five Release repetitions of each real-daemon
test). CI [49652204783](https://github.com/grafite-audio/grafite/actions/runs/49652204783)
passed all six Linux jobs including sanitizers; macOS Release cancelled.
macOS Debug job 152927782639 passed multi_client_demo but the subtractive
test exceeded its 50 s total deadline. At failure (50.193 s), last status
frame was 561152 versus target 613472, with 309 successful status reads
(max 63.934 ms). Final stopped frames were 563200 (roughly 11221 frames/s
averaged over the test failure time), healthy=1, all HTTP counters zero,
27 delivered events and zero late/dropped. This is measured slow progress,
not a demonstrated clock stall or numerical defect. The exact source of
the slow runner scheduling remains unknown. The earlier HTTP reset is
still a diagnostic watch item; a later successful run is not a fix.

### Local numerical checkpoint (2026-12-15)

Maintainer-provided `metrics(1).json` for `e308386d`, retained locally;
SHA-256 `00f8f848b80514ae2dbbabe83d0cbd39d39b4ecd22358e5f4d17488d437c51dd`.
Raw capture itself was not supplied. The report records 759296 mono
frames (15.818667 s at 48000 Hz), 31/31 delivered events, no late/dropped,
nonfinite or clipped output, healthy=1, all 18 initial requested/applied
values equal to their expected values, and zero RMS in silence, release,
CC120 and after-close windows. Selected measured values:

| Metric | Measurement |
| --- | ---: |
| OSC3 baseline | 219.999984005 Hz |
| Retuned | 440.000044592 Hz |
| Bent +2 semitones | 493.883247380 Hz |
| Maximum absolute pitch error | 0.0000538761 Hz |
| Master doubled RMS ratio | 2.0 |
| Oscillator level halved RMS ratio | 0.5 |
| Cutoff 3000 to 120 Hz RMS ratio | 0.0691568479 (-23.2033 dB) |
| Sustain RMS ratio | 1.00003305335 |
| Peak | 0.00726688607 (-42.7730 dBFS) |
| Successful GET status calls | 292 |
| Max GET status duration | 6.052292 ms |
| Last observed HTTP counters | all zero |
| Test elapsed at verification | 15.957194 s |

These are selected null-backend test operating points, not physical
latency, full-volume headroom, or a hardware performance claim.

### Timing follow-up (accepted for develop)

Increase the subtractive harness overall control/measurement deadline
from 50 to 150 s, daemon safety lifetime from 75 to 170 s, and CTest
ceiling from 90 to 190 s. Replace the fixed ten-second frame wait with
an absolute overall deadline and a ten-second no-observed-progress
watchdog. Reject clock regression; propagate transport errors immediately.
Startup and applied-state polling limits, capture capacity (60 DSP s),
all numeric windows and criteria, HTTP limits, driver pacing, SDK and
production code are unchanged. Add deterministic fake-clock regression
cases for slow progress, stall, overall deadline, regression and
transport failure without retry to the existing controller unit test.
The maintainer confirmed the complete local Debug/Release gate and
ALL STABILITY CHECKS PASSED on 2026-12-19 at `158cfe1`. Five Release
subtractive runs took 15.92, 15.91, 15.89, 15.86 and 15.97 s
(mean 15.910 s); multi-client runs took 5.76, 5.72, 5.80, 5.77 and
5.79 s (mean 5.768 s). Total CTest wall time 108.40 s. All ten
executions passed. CI [49657250280](https://github.com/grafite-audio/grafite/actions/runs/49657250280)
passed all six Linux jobs and macOS Release. The latter logged
107 registered tests without failures, including subtractive
controller daemon (49.82 s) and multi-client demo (16.83 s).
macOS Debug job 152945907447 was cancelled with no recorded steps
or retrievable log. The cause is unknown; the documented missing
runner exception applies with the full local gate. The workflow
is not fully green. E4b.2 and E4b.3 are accepted for develop.
The intermittent TCP reset remains unresolved.

### E4 cross-milestone review and E4c.1 acceptance

Static review found no justification for a core refactor: E4a/b added
a declarative instrument, independent controller and numerical tests
without changes to DSP, daemon or SDK. Local HTTP recv/send errors
are not individually counted; zero current counters do not exclude
transport failure. Future diagnostic work should preserve wire
compatibility and avoid retries. The stopped health line precedes
the final HTTP degradation check; consider aligning it separately.
Local CTest inventory verification and STATUS archival are follow-ups.
No independent build, RT audit or hardware claim from the review.

E4c.1 uses the existing ChannelRouting primitive in a prepared
single-output-bus AudioProcessor decorator. An explicit two-index
native host map permits mono duplication, stereo identity or other
channel selection without modifying the graph or logical discovery.
The default stereo direct path and null capture are unchanged.
The controller preserves the strict mono logical contract and reports
it separately from backend status. Regression coverage includes
mapping policy, render hooks, invalid and zero blocks, mute/protection,
allocation interception, null-backend mapping rejection and exact
mono/stereo equivalence on the shipped instrument.

On 2026-12-19 the maintainer confirmed the full local Debug/Release
gate at `39c1a3d` (ALL CHECKS PASSED). Release registered 108 CTest
tests, no failures, optional wheel skipped, 72.81 s wall time; four
Python development tests, frontend controller check and clean Git
working tree confirmed. Focused mapping tests passed in both builds
(ALL CHANNEL MAPPING CHECKS PASSED):

| Test | Debug (s) | Release (s) |
| --- | ---: | ---: |
| processing_allocations | 0.02 | 0.01 |
| subtractive_instrument | 0.09 | 0.02 |
| output_channel_router | 0.01 | 0.01 |
| grafited_capture | 3.39 | 3.24 |
| subtractive_controller | 0.07 | 0.07 |
| CTest total wall time | 3.59 | 3.35 |

Remote CI [50465914696](https://github.com/grafite-audio/grafite/actions/runs/50465914696)
on the exact same commit completed with all eight jobs successful.
Both macOS jobs registered 108 tests with the optional wheel skipped;
subtractive controller daemon took 74.11/73.74 s (Debug/Release),
multi-client demo 25.27/25.72 s. Linux GCC Release passed all 114
registered tests including the mandatory separate wheel acceptance;
ASan/UBSan passed with 113 registered tests (optional wheel skipped);
TSan passed its ten selected concurrency tests. No runner exception
needed. E4c.1 is accepted for develop. The intermittent historical
TCP reset remains a diagnostic follow-up, not a newly observed failure.

### E4c.2 native listening gate and acceptance

Use the validated E4c.1 binary with the shipped mono session, explicit
output_map 0,0 and default CoreAudio stereo device. Keep protection on,
choose low hardware volume and use only service-owned virtual MIDI
(no physical MIDI attachment). Follow the instrument README manual
procedure. Record device type, session/commit, audible observations,
admission outcomes and final daemon log/exit status. Validate note
attack/release, last-note priority and fallback, pitch bend, sustain,
parameter changes, mute/kill and silence after cleanup. Require
advancing processing clock, finite nonzero raw peak, no drops or
invalid blocks, no clipping/nonfinite replacement, no HTTP degradation
and exit zero. Investigate late events rather than assuming physical
latency. Current CoreAudio callback-invalid check contributes to exit
health but detailed callback timing and per-channel acoustic output
are not measured by this procedure.

On 2026-12-19 the maintainer confirmed successful completion of all
manual listening groups using the validated E4c.1 binary and E4c.2
documentation checkpoint `ba6f77d`. The daemon was restarted three
times because the 240 s trial limit was too short for interactive
testing. The only reported issue was relatively low listening volume.
The supplied final daemon.log confirms the following for that run only:

- CoreAudio, 48000 Hz, 512 maximum DSP block, one logical mono output,
  explicit 0,0 map to two native channels, no input buses.
- 4,063,232 processed frames (84.6507 s nominal audio duration);
  85 clock reports with successive increments 47,616..48,128 frames.
- Seven events delivered; zero late or dropped events.
- Raw logical peak 0.0218124 (approximately -33.23 dBFS);
  zero nonfinite samples, clipping or nonfinite replacement.
- Zero mapping, mute and output invalid blocks; no pending mute.
- HTTP degradation and all six reported HTTP counters zero.
- Final healthy=1. The supplied daemon log does not include the
  shell exit marker; healthy and http_degraded are consistent with
  the successful exit path. No separate shell exit status captured.

The other runs and musical observations are maintainer-reported,
not independently verified from logs. Exact physical output device
and volume setting were not supplied. No callback interval, physical
latency, acoustic channel isolation or physical MIDI measurement.
E4c.2 functional listening accepted for develop on this evidence.
E4c.3 remains a separate physical MIDI gate.

Keep the shipped master gain (0.08) and DSP unchanged. The listening
procedure's 0.04 starting value is intentionally conservative; increase
gradually to 0.08 or 0.12 if needed, with output protection enabled.
The final peak alone does not establish gain headroom for every patch
or confirm the last run's master setting. Revisit gain staging with
the ladder/filter and feedback milestones. Extend the manual trial
limit to 600 s; no automated timeout or runtime default changes.

### E4c.3 physical MIDI acceptance

On 2026-12-19 the maintainer confirmed successful functional testing
of both exclusive and merged physical MIDI bindings with the shipped
subtractive session at documentation checkpoint `4cb3a29`, using the
previously validated E4c.1 software. Both supplied daemon logs identify
CoreMIDI source index 0, name MIDI KEYBOARD, CoreAudio at 48000 Hz,
maximum DSP block 512, one logical mono output, map 0,0 to stereo.
They do not print the binding mode or device UID. The functional
mode/ownership and listening evidence is maintainer-reported; do not
infer which binding belongs to a log or attribute delivered events
to individual producers from aggregate counters.

| Diagnostic | daemon(1).log | daemon(2).log |
| --- | ---: | ---: |
| Processed frames | 7220224 | 2863104 |
| Nominal audio seconds | 150.4213 | 59.6480 |
| Clock reports | 151 | 60 |
| Native accepted | 422 | 234 |
| Total events delivered | 423 | 234 |
| Raw peak | 0.0110628 | 0.0109596 |
| Peak dBFS | -39.12 | -39.20 |
| Healthy | 1 | 1 |

Successive clock reports increased by 47616..48128 frames in both
runs. All recorded native full, out_of_order, clock_unavailable,
time_range, invalid, malformed, busy_callbacks, timing_adjustments,
max_adjustment_frames and cleanup_errors counters were zero. All
reported late/drop, nonfinite, clipping/replacement, mapping/output/
mute invalid blocks, mute_pending, HTTP degradation and HTTP
counters were zero. In aggregate, 656 native accepted events, 657
delivered events and 10083328 processed frames (210.0693 s).
Both logs have healthy=1, but shell exit markers are not included.
No quantitative physical latency or acoustic measurement; no exact
hardware model, pedal availability or UID established. Preserve
the distinction between maintainer observations and aggregate
diagnostics. E4c.3 functional acceptance and E4c closeout accepted
for develop. No source or binary modifications in this checkpoint.

E4d.1 is next. The existing ParameterDescriptor validates continuous
finite bounds; ParameterEvent transports ID plus binary64, and
session initial targets, preset restoration and daemon admission
already use descriptor acceptance. Investigate additive discrete
metadata and validation on the existing path before exposing runtime
waveform controls. Preserve old event representation, session
compatibility and the validated native baseline. No DSP or protocol
implementation in this documentation commit.

### E4d.1a discrete parameter foundation (accepted)

Extend the existing numeric descriptor with a bounded optional list
of stable int32 choices and symbolic keys. Exact membership validation
is shared by the parameter bank, ingress, session initial state, preset
restore and service admission. Continuous descriptor behavior and the
binary64 ParameterEvent representation are unchanged. Voice route
compatibility additionally requires identical choice lists; continuous
MIDI CC interpolation rejects discrete destinations (no implicit mapping).
Prepared applied-target handles validate bounded copied numeric choice
codes and suppress nonmember reports without allocation.
Daemon discovery emits choices only for discrete parameters, and both
independent SDKs decode and validate the metadata with legacy absence
support. No session/preset schema change, no oscillator implementation
or instrument graph change yet. The public experimental C++ DTO layout
changes and requires rebuilding consumers. Core, ingress, synthetic
session/preset, prepared applied targets, allocation interception,
voice compatibility, serializer and SDK regressions added to existing
targets. Manual
native instrument examples now use port 8765, with a different explicit
port if occupied; automated test ports and runtime defaults unchanged.

On 2026-12-20 the maintainer confirmed all local tests passed at
`f64de10`. Remote CI [50486915948](https://github.com/grafite-audio/grafite/actions/runs/50486915948)
completed successfully on that exact head: all eight jobs, including
both macOS configurations, Linux ASan/UBSan and TSan, inventory
checks, mandatory wheel acceptance and independent application builds.
No runner exception. E4d.1a accepted for develop. Main unchanged.

### E4d.1b.1 generic dynamic oscillator (accepted)

Preserve grafite.oscillator@1.0 and its two audio ports, defaults and
sample formulas; factor the sample kernel and register the separate
grafite.dynamic_oscillator@1.0 with an additional parameters event input.
Eight discrete waveform codes are defined in the DSP reference.
Normal updates crossfade from current shape weights at a shared phase
over ceil(transition_seconds * sample_rate) samples (default 5 ms,
0..1 s); initialization is immediate and repeated targets do not
restart. Retargeting, invalid values, reset and invalid-frequency
semantics are explicit; no allocation or new graph machinery in DSP.
Pulse variants retain their mathematical DC offsets. No claim of
alias-free modulation or inaudible switching for arbitrary controls.

Existing oscillator_waveforms, module_registry, module_catalog,
processing_allocations (shared probe) and session_control regressions
extend coverage: fixed-waveform equivalence, residual energy, sample
partitioning, interrupted crossfade, target/reset, real session startup
and daemon admission/snapshot for a discrete waveform. The test fixture
is not a shipped instrument. On 2026-12-20 the maintainer confirmed
the full local software gate and supplied focused Debug/Release logs
at the E4d.1b.1 checkpoint:

| Test | Debug (s) | Release (s) |
| --- | ---: | ---: |
| processing_allocations | 0.02 | 0.01 |
| module_registry | 0.01 | 0.01 |
| oscillator_waveforms | 0.01 | 0.00 |
| module_catalog | 0.02 | 0.00 |
| session_control | 0.06 | 0.00 |
| Total wall time | 0.13 | 0.03 |

ALL DYNAMIC OSCILLATOR CHECKS PASSED. CI
[50607206039](https://github.com/grafite-audio/grafite/actions/runs/50607206039)
on `e06f1a5` has all eight jobs successful, including macOS Release.
E4d.1b.1 accepted for develop without runner exception.

### E4d.1b.2 instrument waveform controls (software accepted)

Replace the three fixed oscillator types in the shipped declarative
instrument with the generic dynamic module, preserving constructor
waveforms, tuning, mixer, envelopes, filter, audio and MIDI topology.
Three independent parameter queues expose waveform codes (21 controls
total); no source changes to core, DSP, SDK or daemon. The Python
controller validates exact code/key metadata and supports symbolic
waveform commands and numeric set, with raw and symbolic targets.
Legacy instruments without those controls are intentionally rejected
by this version of the controller before stream creation.

Extend subtractive_instrument with baseline comparison to the
reconstructed legacy oscillator graph, isolated per-oscillator
changes, block partition, stopped targets and persisted preset recall.
Extend controller unit and independent real-daemon tests; the latter
applies all 21 controls and measures the square/sine third-harmonic
ratio in existing coherent windows (no extra window/timeout change).
On 2026-12-20 the maintainer confirmed the full local gate and
provided focused logs, seven tests passed in both configurations
(16.62 s Debug, 16.16 s Release); subtractive_controller_daemon
15.88 s Debug, 15.99 s Release, consistent with the earlier five-run
Release mean 15.91 s. CI [50608363756](https://github.com/grafite-audio/grafite/actions/runs/50608363756)
completed 8/8 on e94fd99. E4d.1b.2 software accepted.

The maintainer explicitly deferred physical tests while away from
the MIDI keyboard. Preserve the E4c hardware baseline, but do not
infer acceptance of later DSP or controls. Continue the E4d software
increments with local and CI gates; schedule consolidated physical
listening after E4d software, before final acceptance/promotion.
Waveform, tuning, articulation, modulation, ladder and external
input/feedback checks (as applicable) remain open for hardware.
Port 8765 and existing 600 s manual limit retained. No physical
latency or callback timing claim; no main promotion.

### E4d.1c musical tuning (software accepted)

Generic grafite.pitch_scale@1.0 scales mono frequency by octave code
0..5 (offsets -3..+2) and cents (-100..100). Combined linear ratio
smoothing uses the existing ParameterSmoother (default 20 ms).
Neutral defaults preserve the original instrument tuning ratios,
including the +7 cent second oscillator and octave-down third
oscillator. A shared master pitch scale precedes the three legacy
tune gains; one pitch scale follows each. Only cents is exposed on
the master; both range and cents on each oscillator (28 controls).
The old tune control is still a relative base ratio. Register labels
are relative to that base, not absolute pitch feet. The 64 ft choice
is a three-octave offset, not a dedicated LFO; independent oscillator
3 low range remains E4d.2. No change to MIDI note controller, phase,
audio output, gain staging or daemon protocol.

Extend dynamic_synthesis_parameters, registry/catalog, allocation
probe, instrument sample-equivalence/preset tests, characterization
and independent controller/daemon regression. The existing final
440 Hz sine window exercises octave and opposing master/fine
offsets without adding a measurement window or relaxing timeout.
On 2026-12-20 the maintainer confirmed all local tests and checks
passed at dad79de. CI [50609998497](https://github.com/grafite-audio/grafite/actions/runs/50609998497)
completed successfully on that head, all eight jobs including Linux
sanitizers and both macOS configurations. E4d.1c software accepted.
Physical tests deferred as above.

### E4d.1d.1 glide and note priority (software accepted)

Retain grafite.midi_note_controller@1.0; the new
grafite.articulated_midi_note_controller@1.0 uses the same class and
MIDI held-note state with an opt-in separate parameter port. Three
controls: glide seconds 0..5, priority last/low/high, mode legato/always.
Default zero glide, last priority, legato preserves the old sample
outputs and existing gate/kill semantics. Linear Hz ramps are
sample-accurate, retarget from current pitch, and latch duration at
transition start. Bend remains independent and immediate. Parameter
updates precede MIDI at equal offsets. No change to envelope or
retrigger behavior yet; E4d.1d.2 will add explicit musical retrigger
without abusing the emergency kill path.

The instrument replaces only the notes module type, adds a dedicated
service-owned articulation queue, and exposes 31 controls.
Regression coverage extends midi_controls (default equivalence,
priority, interrupted glide, detached attack, sustain, bend, kill,
reset and block partition), allocation probe, registry/catalog,
instrument baseline and preset count, offline glide characterization
and independent controller/daemon. The daemon test sets nondefault
priority and verifies that a later lower note does not steal the
higher note; existing analysis windows and timeout unchanged.
On 2026-12-20 the maintainer reported a single Debug test failure
at a1f9ce4: module_registry assumed the parameter input was the
last declared port. Actual declaration order is MIDI input,
parameter input, then seven mono audio outputs. The supplied CTest
log reports midi_controls, monophonic_voice, subtractive_instrument,
subtractive_characterization and subtractive_controller_daemon
(15.96 s) passing; the optional wheel was skipped. The chained
full gate stopped at Debug CTest, so Release is not yet validated.
Correct the registry regression to check both ingress capabilities,
the three parameter descriptors, seven outputs and the legacy
eight-port shape explicitly. No production code change or relaxed
acceptance criteria. On 2026-12-20 the maintainer confirmed the
corrected local gates passed at 67c1a6b. CI
[50612233257](https://github.com/grafite-audio/grafite/actions/runs/50612233257)
completed successfully on that checkpoint (all eight jobs, including
both macOS configurations and Linux sanitizers). E4d.1d.1 software
accepted. Physical listening remains deferred; main unchanged.

### E4d.1d.2 envelope retrigger (software accepted)

Preserve all existing module contracts. Opt-in
grafite.retrigger_midi_note_controller@1.0 adds a fourth articulation
parameter and an eighth sampled output, retrigger.
grafite.retrigger_adsr@1.0 adds a third sampled input (retrigger).
Both reuse existing classes and state; no extra note tracker or
envelope implementation. The retrigger output is distinct from
gate and CC120 kill. Three policy choices: legato (0, default),
note_on (1, final selected note received a positive Note On at this
sample), selection (2, additionally a change of selected eligible
note). Pulses only while gate remains high across the sample and
no kill occurred. Parameters precede MIDI; events coalesce to the
final eligible selection. Ordinary gate edges still attack/release.
ADSR restarts attack from current level, not zero; kill resets
first. A zero-duration stage may still step. The new input uses
positive finite per-sample trigger semantics, not an edge detector.

The shipped graph routes the same retrigger pulse to both envelopes
and exposes keyboard.retrigger (32 controls total), leaving default
patch, glide, gain and MIDI ownership unchanged. Regressions cover
legacy port metadata and sample-equivalent default audio, exact
pulse/ADSR trajectories, duplicate notes, priority and sustain,
same-sample kill precedence, allocation interception, block
partitioning, controller admission/metadata and offline instrument
characterization. The real-daemon capture also schedules a repeated
selected note during a half-sustain sine segment and compares local
RMS before and during the renewed attack without expanding the
existing analysis windows or timeouts.

On 2026-12-20 the maintainer confirmed all local tests passed at
`1eb136fe7640aee7391e638b97d4a8aba512d1a4`. No new full local
transcript was supplied; the acceptance records the maintainer's
confirmation. CI [50614051364](https://github.com/grafite-audio/grafite/actions/runs/50614051364)
completed successfully on that exact head: Linux GCC and Clang
Debug/Release, ASan/UBSan, TSan and macOS Debug/Release, all eight
jobs successful, no runner exception. E4d.1d.2 software accepted.

### E4d.1 closeout and E4d.2 handoff (2026-12-20)

E4d.1 is software accepted in full: discrete parameter contract,
dynamic oscillators and independent waveform selection, musical
tuning, glide, note priority and musical envelope retrigger.
The shipped instrument exposes 32 musical controls; the built-in
registry contains 14 module recipes. The last validated software
commit is `1eb136fe7640aee7391e638b97d4a8aba512d1a4`.
Main remains `cdc3979c81b55ff08879814bc83dabaf8f3f581e`.
The maintainer requested a pause before E4d.2; this documentation
checkpoint introduces no code, configuration or test changes.

Resume by verifying develop and reading the current architecture,
DSP reference, roadmap and instrument session/controller. Review
the accumulated E4d.1 architecture before coding: compatibility of
module contracts, prepared processing allocation and bounded work,
redundancy and technical debt, pitch/control units and routing,
headroom and existing numerical regression coverage. Then scope
coherent E4d.2 increments for deterministic white/pink noise,
source enable/level, oscillator 3 independent frequency/low range,
modulation mix/wheel and pitch/filter destinations, and keyboard
tracking. Reuse generic DSP and prepared graph connections; do not
assume that any particular routing or noise algorithm has already
been selected. Preserve the accepted default patch wherever
compatible, keep the current event/SDK contracts and test gates,
and review any needed changes explicitly. No E4d.2 implementation
or new architecture audit is claimed at this checkpoint.

Physical listening remains open for all E4d feature groups.
Retain the earlier E4c hardware evidence separately and perform
the consolidated E4d native gate after software acceptance, using
port 8765 for manual loopback tests and the documented safeguards.
Do not promote to main without explicit maintainer authorization.

### E4d.2a generic noise source (software accepted)

Preliminary architecture review approved by the maintainer. Preserve
existing contracts, declarative routing and independent SDK; no graph
cycles or daemon-specific instrument logic. Split E4d.2 into six
increments (ROADMAP). Add grafite.noise@1.0, with PCG32 and a bounded
15-row Voss–McCartney pink generator, continuously advancing both
colors with a smoothed discrete selection. Seed is setup configuration;
reset is deterministic. See DSP reference for normalization and spectral
limits. Built-in count becomes 15; shipped instrument remains unchanged
at 32 controls. Tests cover numerical statistics and octave PSD slopes,
block partitions, color transitions, registry/catalog, allocation probe,
preset/session and daemon control admission plus null smoke. Full
local Debug/Release and development/frontend gates confirmed by the
maintainer on 2026-12-20. Focused Release output supplied: noise
0.05 s; six allocation/registry/catalog/preset/control/smoke tests
passed (1.09 s total). CI [50632632056](https://github.com/grafite-audio/grafite/actions/runs/50632632056)
completed 8/8 on cdfb0d51843930c331fe76d5c53103fcc404c2e8.
No new physical or real-time deadline evidence.

| Rate (Hz) | White RMS | Pink RMS | White slope (dB/oct) | Pink slope (dB/oct) |
| ---: | ---: | ---: | ---: | ---: |
| 44100 | 0.576482 | 0.149197 | -0.049144 | -3.17898 |
| 48000 | 0.577497 | 0.143162 | -0.0286596 | -3.18571 |
| 96000 | 0.576266 | 0.141217 | -0.0434877 | -3.19346 |

### E4d.2b audio source controls (software accepted)

Add generic grafite.signal_enable@1.0 with discrete off/on and
sample-domain ramp. Keep all existing module and parameter contracts.
Integrate one noise source and four independent audio-path switches
after the level gains; oscillator/noise generation remains free-running
for subsequent modulation. Default all oscillators enabled, noise
disabled, white, level 0.5. Fixed mixer divisor remains 12; default
patch sample equivalence is a required regression. No RMS compensation
or automatic normalization. With four sources at application unity
level the conservative mixer peak bound is 1/3; arbitrary generic
gain targets of 4 can exceed unity (16/12) before resonance.
The instrument exposes 38 controls, registry 16 types. Tests cover
ramp and reset, allocation probe, source continuity, separate levels,
preset capture/rebuild, headroom and independent controller/daemon.
Maintainer confirmed all local gates on 2026-12-20, including
signal_enable (0.01 s) and subtractive_characterization (0.18 s).
CI [50634720042](https://github.com/grafite-audio/grafite/actions/runs/50634720042)
completed 8/8 on c5abe1f5d75475061f4b71b45ac2726dbf4b3e21.

| Characterization | Measured |
| --- | ---: |
| Four-source mixer peak | 0.327421 |
| Four-source filter peak | 0.287542 |
| Four-source output peak | 0.0222658 |
| Default peak | 0.0105302 |
| Default RMS | 0.00276592 |
| Stress peak | 0.315493 |
| Deliberate overload peak | 15.7747 |

OSC frequencies 440, 441.783 and 220 Hz; SVF response agrees with
the analytical values 0.974156, 0.0282236 and resonant gain 4.
No physical or real-time deadline evidence.

### E4d.2c independent oscillator frequency (software accepted)

Add generic grafite.frequency_source@1.0 before OSC3's existing
base ratio and octave/fine tuning. Follow mode receives master-tuned
MIDI frequency; fixed mode uses its own Hz target, independent of
notes, bend, glide and master tune. Both modes support the additional
low register (1/64), independent of the existing octave range. Default
follow/normal preserves the previous path. No oscillator phase reset,
graph mutation, daemon specialization or changes to existing contracts.
Expose three new controls (41 total, 17 registered module types).
Tests cover four modes, sample-domain ramps and phase, independent
MIDI behavior, default equivalence, allocation probe, preset and
independent controller/daemon regression. Maintainer confirmed all
local gates on 2026-12-20, including frequency_source (0.01 s) and
subtractive_characterization (0.24 s); focused total 0.25 s.
CI [50636089515](https://github.com/grafite-audio/grafite/actions/runs/50636089515)
completed 8/8 on e8e1be5d748ff320729f06cb5d638e04bda844b3.

| Mode | Register | Measured Hz |
| --- | --- | ---: |
| Follow | Normal | 220 |
| Follow | Low | 3.4375 |
| Fixed | Normal | 320 |
| Fixed | Low | 5 |

Prior OSC, SVF, four-source headroom and default/stress/overload
metrics match the accepted E4d.2b record. No physical or new deadline
evidence.

### E4d.2d modulation mix and pitch modulation (software accepted)

Add generic grafite.crossfade@1.0 and grafite.pitch_modulation@1.0.
Use the existing control math, modulation depth, signal enable and
MIDI wheel output. Raw OSC3/noise taps feed a linear blend and CC1
multiplication; independent depth (0..12 semitones, default 2) and
enable (default off) per OSC1/2. Mix defaults to OSC3. MIDI CC1
0..127 maps to 0..1, no implicit wheel smoothing; CC121 clears
the wheel. Semitone CV is exponential, with a neutral exact path.
Pulse DC is retained; no implicit normalization. No self-modulation
of OSC3, no cycle or scheduling changes. Five new persistent musical
controls (46 total), 19 built-in types; live wheel is MIDI state,
not a preset scalar. Tests cover transitions, bounded numeric
behavior, source-tap independence, full modulation trajectories,
phase, allocation, presets, discovery and real daemon pitch plateaus.
Local Debug build reported a compile error in test_pitch_modulation.cpp
on 2026-12-20: a const output-view array cannot bind to the mutable
span required by ProcessContext. CI run
[50640624546](https://github.com/grafite-audio/grafite/actions/runs/50640624546)
on da1e904 completed with seven failed jobs and TSan successful.
The follow-up removes the const qualifier from that test array only;
no production code, numerical assertions or timeouts changed.
Maintainer confirmed all local gates on 2026-12-20 after the fix,
including pitch_modulation (0.00 s), subtractive_characterization
(0.35 s), focused total 0.36 s. CI
[50642472379](https://github.com/grafite-audio/grafite/actions/runs/50642472379)
completed 8/8 on 0a9ec244dcdc853877b9a61e77e4b2262e52e6c1.
Full-depth pitch ratios 0.5 and 2.0; the E4d.2b/c oscillator,
SVF, source headroom and patch metrics remain unchanged. The native
listening gate remains pending.

### E4d.2e/f cutoff modulation and keyboard tracking (software accepted after consolidation)

Introduce grafite.modulated_svf@1.0, sharing the existing SVF kernel
and scalar metadata, with a fourth mono cutoff_octaves input.
grafite.svf@1.0 retains its original ports/options and semantics.
Cutoff is (base Hz + additive Hz) multiplied by 2^octaves before
the effective cutoff clamp; nonpositive base sum reaches the lower
bound, invalid CV is neutral, octaves are bounded to +/-16.
The filter envelope remains additive in Hz. Reuse the common
wheel-weighted source blend, modulation depth, enable and control
math. New grafite.frequency_tracking@1.0 emits relative octave CV,
depth 0..1, A4 reference in the example, cached log2 for constant
pitch. Track notes:frequency before master/per-oscillator tuning:
glide and bend participate; pitch modulation and OSC3 fixed mode do
not. Tracking is independent of CC1. Neutral defaults preserve
the old patch samples; filter modulation defaults off, depth 1 octave,
tracking 0 percent. Three persistent controls (49 total), 21 native
types, 42 session modules and 35 ingress queues. No new feedback,
scheduler, MIDI or transport contract.

Existing SVF sessions remain valid. The updated example uses a
different receiver type, so earlier filter cutoff/Q preset entries
are rejected by the strict generic validator unless explicitly
migrated by the application/user; matching keys and units alone do
not authorize substitution. A focused test checks old receiver
acceptance, new receiver rejection, and explicit migration of the
two known entries with the new controls at neutral defaults.
No global preset aliases or automatic migration UI introduced.

Regression coverage: four filter modes, two-channel isolation,
extreme CV, zero/invalid inputs, block partition, tracking ramp/reset,
old filter equivalence, analytic cutoff/response, sample-domain TPT
reference, joint pitch/filter source routing, default patch, preset
round trip, allocation probe, discovery and real daemon RMS checks.
Informational offline timings for legacy/neutral/active SVF and
default/combined instrument; not callback deadline certification.
No hard machine-dependent timing assertions, new deadlines or
capture-capacity changes. On 2026-12-20 the maintainer reported a
successful Debug build and 112/114 tests passing, one failing
(subtractive_characterization) and one skipped (python_client_wheel).
The new filter_modulation, state_variable_filter, allocation and
subtractive_instrument tests passed; the real daemon regression
passed in 33.47 s. CI run
[50644926164](https://github.com/grafite-audio/grafite/actions/runs/50644926164)
on 4b037c8 completed with seven failed jobs and TSan successful;
inspected Linux/macOS and ASan/UBSan logs reproduce MIDI admission
failure. The combined fixture had submitted CC1 at frame 30000
before performance events starting at frame 16000, violating strict
nondecreasing queue timestamps. The follow-up merges fixture
timelines with a stable sort before admission, retains all absolute
frames and equal-frame order, adds failure diagnostics and checks
the CC1 trajectory explicitly. No production code, queue policy,
numerical tolerance, timeout or capacity changed.
The maintainer confirmed the full local Debug/Release gates at
5e77f85af37bd57f93ca92103fd864cc0f90c10a on 2026-12-20.
Focused Release tests: filter_modulation 0.04 s,
subtractive_characterization 0.46 s (0.51 s total).

| Characterization | Local Release result |
| --- | ---: |
| Modulated cutoff range (Hz) | 306.25..10309.4 |
| Full keyboard tracking gain, MIDI 57/69/81 | 0.8 / 0.8 / 0.8 |
| Full-depth pitch ratios | 0.5 / 2 |
| Combined modulation peak / RMS | 0.0103403 / 0.00365838 |
| Legacy SVF (ns/sample) | 8.09521 |
| Neutral modulated SVF (ns/sample) | 7.54606 |
| Active modulated SVF (ns/sample) | 12.0288 |
| Default instrument (ns/sample) | 65.3136 |
| Combined instrument (ns/sample) | 66.4206 |

Original oscillator, SVF response, source-mixer headroom and
default/stress/overload metrics match the E4d.2d baseline.
One offline timing observation, not a deadline or worst-case proof;
the combined instrument observation is about 1.7% above default.

CI [50646588587](https://github.com/grafite-audio/grafite/actions/runs/50646588587)
completed 7/8: all four ordinary Linux configurations, ASan/UBSan,
TSan and macOS Release passed. macOS Debug compiled and passed
subtractive_characterization, but subtractive_controller_daemon
exhausted its 150 s overall deadline in the killed phase, target
frame 1555328. Final daemon diagnostics: 1512448 frames, 100 events
delivered, zero late/dropped events, zero nonfinite or clipped output,
healthy=1. Recent observed rates about 9537..10324 frames/s.
This was an executed test failure, not runner cancellation or
a completed integration proof; no full CI acceptance claimed.

### E4d.2 consolidation (software accepted)

Review of the actual E4d.2 diff against 586a500: production changes
are confined to generic DSP headers, built-in registration and
semantic contracts. No core scheduler, daemon, transport or backend
source changes. The example uses explicit acyclic sampled-signal
routing, setup-only seed and reference configuration, exact
neutral paths, and distinct unit-bearing parameter targets.
The allocation probe and local/remote numerical results support
bounded processing at tested operating points, not a guarantee of
native real-time deadlines. Known follow-ups: native listening,
explicit application-owned filter preset migration, pink/white
level difference and pulse DC behavior (both intentional), and
ladder-specific nonlinear stability and response validation.

The real daemon integration experiment has grown as coverage
increased. Retain all measured phases, command receipt checks,
target-state checks, numerical thresholds, 12000-frame settling
guard, full-prefix finite/bound/silence/kill verification, 60 s
capture capacity and 150/170/190 s experiment/daemon/CTest deadlines.
Use a 12000-frame stationary pitch/gain/silence window, coherent
for 220/440/640/880 Hz, with >120 cycles for the bent note.
Retain 24000 frames for white/pink noise, 10 Hz low frequency,
pitch plateaus and filter modulation contrast. Compute RMS using
the actual verified window length. Merge the unmeasured OSC3
restore interval into the fixed-mode transition while still
checking the enable, fixed mode and fine tuning targets. Unit
tests pin the two window classes. This reduces planned DSP time
by about 5.5 seconds, not counting variable request overhead,
without changing frequency, gain, contrast or silence thresholds.
No production source changes. The maintainer confirmed the
consolidation gate on 2026-12-20 at
686b5c46f9a8d97dd8a60732a9a0e68b3c8f40cf: Debug controller
0.21 s and daemon 27.55 s (27.77 s total); Release controller
0.07 s and daemon 27.57 s (27.64 s total). Python development
(4 tests), web controller, synchronization and clean diff/status
checks all passed. Compared with the earlier reported 33.47 s
Debug daemon run, the measured reduction is 5.92 s (17.7%).
CI [50648218181](https://github.com/grafite-audio/grafite/actions/runs/50648218181)
completed 8/8, including the formerly failing macOS Debug job.
The consolidated E4d.2 software gate is accepted; no native
hardware evidence or main promotion is implied.

### E4d.3a linear ladder (software accepted)

Introduce grafite.linear_ladder@1.0, a standalone multichannel
four-pole low-pass TPT filter with analytically solved instantaneous
negative feedback. Explicit ports: audio, cutoff_cv (Hz),
resonance_cv (ratio), cutoff_octaves; audio output and parameters
event input. Parameter IDs cutoff=1 and resonance=2, base cutoff
5..20000 Hz (default 1000), raw feedback coefficient 0..3.8
(default 0), setup smoothing_seconds 0..60 (default 0).
Cutoff semantics match the modulated SVF; resonance is not Q.
A fixed-coefficient linear ladder is strictly below the theoretical
oscillation threshold k=4. Cutoff denotes individual pole frequency,
not the overall -3 dB point. No drive, clipping or gain compensation.
Per-channel four-state memory, coefficient cache, finite output guard,
channel-local invalid input reset and prepared RT reset.
No implicit graph feedback, no dependency, no callback allocation.
See architecture/dsp.md for the mathematical contract.

The linear type is deliberately a separate usable reference for
the future nonlinear model, which may have a different resonance
range and drive semantics. The shipped subtractive session remains
unchanged (42 modules, 35 ingress queues, 49 controls, modulated SVF).
22 built-in registered types. E4d.3b will design and validate a
bounded nonlinear solver before integration; E4d.3c will address
preset migration and musical parameter mapping, contours and
decay/release switching. No automatic Q-to-resonance substitution.

Tests: independent complex transfer response at 44.1/48/96 kHz,
DC gain, first impulse sample (no hidden feedback delay), exact
event/CV ramp equivalence, partition invariance, extreme CV at
multiple rates, channel isolation, invalid input and reset,
registry/semantic metadata and allocation probe. Informational
offline fixed/active coefficient timing; not a native deadline
guarantee.

Maintainer reported focused local Release checks on 2026-12-20:
filter_modulation 0.03 s, linear_ladder 0.05 s,
subtractive_characterization 0.46 s (0.55 s total). The pole gain
at k=0/2/3.8 is 0.25/0.5/5, DC gain 1/0.333333/0.208333.
Local fixed and active ladder timings 13.7275 and 12.7762 ns/sample;
SVF legacy/neutral/active 8.36397/7.67725/12.2426 ns/sample.
Instrument default/combined 66.5885/68.8468 ns/sample; all prior
oscillator, cutoff, tracking, headroom and RMS observations match
the E4d.2 record. Timings are descriptive, not a deadline proof.

CI [50650051632](https://github.com/grafite-audio/grafite/actions/runs/50650051632)
completed 7/8: Linux GCC Release failed multi_client_demo, not
linear_ladder. Effect controller received a successful status
response with clock_anchor_frame=null after observing frame 33792.
The clock contract permits an absent snapshot when the reader
overlaps the audio writer; the exact cause of this individual
absence is not directly instrumented. Both example controllers
incorrectly required an observation on every read. The follow-up
allows at most four successful read attempts separated by 2 ms
pauses only when a validated status lacks a clock anchor. Every
attempt still validates generation, epoch, graph, rate, block and
mute state; transport or other invalid status errors propagate
immediately. A frame of zero remains valid. Exhaustion is an
explicit error. No command retries, fabricated anchors, changes
to SDK/daemon/core or deadline/acceptance relaxation. C++ and
Python unit tests cover absence, exhaustion, valid zero and
failure propagation. The maintainer confirmed full Debug/Release
local gates and five consecutive Release multi_client_demo runs
on e39a40399b3410a0c092a4739fe54be047819d69: 5.82, 5.80, 5.82,
5.77, 5.78 s (28.99 s total), ALL STABILITY CHECKS PASSED and
ALL CHECKS PASSED. CI
[50653471728](https://github.com/grafite-audio/grafite/actions/runs/50653471728)
completed 8/8, including Linux GCC Release. E4d.3a is accepted;
no native or main promotion evidence implied.

### E4d.3b nonlinear ladder (native-rate reference accepted)

Introduce grafite.nonlinear_ladder@1.0, a separate four-pole TPT
module with a single soft-saturating input/feedback junction.
Keep the linear reference and the subtractive session unchanged.
Input gain drive d (ratio 0.25..8, default 1) multiplies the
external input only; feedback k (ratio 0..6, default 0)
operates inside the saturation S(z)=z/sqrt(1+z*z). For fixed
state and coefficients the four-pole output is G^4*u+m; solve
u=S(d*x-k*m-k*G^4*u) with a monotonic scalar residual.
Eight safeguarded Newton iterations and at most forty bisection
iterations, no unbounded convergence loop. Zero feedback uses a
direct saturation, exact rest remains zero even for k>4.
The small-signal model is d times the linear transfer, and
the oscillation threshold remains k=4. Seeded oscillation is
intentional above threshold, with amplitude determined by the
nonlinearity; no implicit excitation or output limiter.
Four stage states per channel; shared coefficients and smoothers.
No callback allocations, no graph feedback cycle, no added
dependency, no circuit-level equivalence claim.

Same cutoff and mono CV law as the linear reference, except
resonance is clamped to 0..6. Drive is a persistent sample-
accurate scalar (ID 3), not a new audio-rate CV port. Setup
channels and smoothing semantics unchanged. No oversampling or
gain compensation. A conservative uniform state/output bound
for finite input follows from the saturation and the allowed
TPT cutoff range (see architecture/dsp.md); this is not a
guarantee of normalized amplitude or arbitrary musical quality.

Before the candidate, a separate Python recurrence experiment
at 44.1/48/96 kHz, 1000 Hz cutoff, drive=1 and a 0.01 impulse
showed decay at k=3.8, sustained RMS about 0.0945 at k=4.5 and
0.157 at k=6, with frequencies near 1000 Hz. At 48 kHz,
cutoff 3000 Hz, k=1, drive=4, a 440 Hz tone gave third-harmonic
ratio about 0.0776 at amplitude 0.5. At cutoff 18000 Hz, k=0,
drive=4, 9000 Hz amplitude 0.8, the folded 3 kHz component was
about -20.8/-38.8/-68.0 dBc at 48/96/192 kHz native processing
rates respectively. These are exploratory model results, not
compiled C++ or native hardware evidence. The significant
48 kHz alias is a quality follow-up, not a passed anti-aliasing
criterion. Review oversampling/filtering before selecting
instrument defaults or claiming high-drive alias performance.

Tests: independent extended-precision bisection oracle and residual,
small-signal complex response against the accepted linear module,
zero-state invariance and seeded oscillation at three rates,
harmonic compression and alias diagnostic, sample-accurate
cutoff/resonance/drive ramp and init/rejection, variable CV stress,
NaN/Inf neutrality, channel reset and isolation, block partition,
registry/semantic metadata and prepared allocation/reset probe.
Informational fixed and active timing, no machine-dependent gate.
23 registered built-ins. Shipped session still uses modulated SVF
with 42 modules, 35 ingress queues and 49 controls.

Maintainer confirmed full local gates and focused Release tests at
ffafdc763f391c40015ce47f1a5832ee4683dbc0. Four focused tests in
0.69 s: filter_modulation 0.03, linear_ladder 0.05, nonlinear_ladder
0.12, subtractive_characterization 0.48 s. CI
[50655210589](https://github.com/grafite-audio/grafite/actions/runs/50655210589)
completed 8/8. Solver maximum error 9.99312e-13, residual
9.99645e-13. Small-signal pole gains 0.25/0.5/4.99999 at
k=0/2/3.8; complex errors 3.82138e-14/3.02199e-13/6.10465e-6.
At 44.1/48/96 kHz, respectively, seeded k=4.5 oscillation
999.924/999.923/999.921 Hz, RMS 0.094461/0.094462/0.0944692;
k=6 oscillation 999.261/999.254/999.226 Hz, RMS
0.157224/0.157231/0.157297. Quiet/loud third harmonic ratios
4.69387e-9/0.077614, loud second harmonic ratio 1.98745e-16.
Folded 3 kHz component -20.7773/-38.7578/-67.9969 dBc at
48/96/192 kHz native processing. Stress peaks at 8/44.1/48/96
kHz 1.67034/1.98984/1.04738/0.118622; a primitive is not a
limiter. All previous instrument response and headroom metrics
unchanged. Offline fixed/active nonlinear timings 32.2987/33.0613
ns/sample, linear 14.3156/12.9361, active SVF 12.3068.
Native-rate reference accepted as software, not an alias-free
or physical-real-time qualification.

### E4d.3b quality follow-up: fixed-factor oversampling (software accepted)

Add grafite.oversampled_ladder@1.0, a distinct module with the
same scalar and sampled-CV interface as nonlinear_ladder plus
immutable integer factor=2 or 4 (default 2). The native module
retains its parameter/port contract and numerical sample kernel;
extract the common nonlinear channel function, preserving its
operation order. No new dependency or graph/backend scheduling.
Use streaming polyphase interpolation and symmetric decimation
FIRs, 64*factor+1 Blackman-windowed sinc taps, normalized DC,
cutoff 0.44 times host rate. Phase zero decimation preserves
64 host frames of FIR group delay (32 + 32). This is in addition
to the ladder phase response, not automatic graph compensation.
Host-domain smoothing, cutoff clamping and parameter admission
are unchanged; effective control tuples are delayed by 32 host
frames and held for the factor internal steps to align nominal
input FIR group delay. Targets reflect the admitted host timeline,
not delayed output. Immutable setup factor; no live switching,
implicit interpolation of CVs, fractional delay or automatic
latency compensation. Per-channel FIR/ladder state and control
history reset without allocation; nonfinite audio clears only
the affected channel including FIR history.

Independent exploratory Python/SciPy convolution and nonlinear
recurrence at 48 kHz host reproduced the native alias case and
estimated 3 kHz folded components -20.7773/-38.7577/-68.0056 dBc
for factors 1/2/4, fundamental amplitudes 0.99027/0.78985/0.74833.
Thus oversampling changes more than alias magnitude: prewarping
and saturation sampling also change the high-frequency response.
At 18 kHz the designed FIR pair is nearly flat; transition near
20..24 kHz is intentional. At 48 kHz, nominal FIR delay 1.333 ms;
at other rates the delay remains 64 frames, not fixed seconds.
Model estimates are not compiled C++ results. Focused gates require
alias below -35 dBc at 2x and -60 dBc at 4x for the measured case,
independent FIR convolution/phase/DC/passband/image/stopband
checks, offline high-rate reference including delayed drive and
CV, small-signal complex pole response including FIR delay,
seeded oscillation, smoothing/rejections, partition invariance,
extreme CV and finite input, channel-local invalid input reset,
registry/semantic metadata and prepared allocation/reset probes.
Timings at both factors in host ns/sample are informational.

At ed92477ec7e11d4b48c1308d85a27ae24211ca58 the maintainer
reported ALL OVERSAMPLING CHARACTERIZATION CHECKS PASSED
(5/5, 0.86 s: SVF modulation 0.02, linear 0.05, nonlinear 0.12,
oversampled 0.22, subtractive characterization 0.45).
CI [50657459515](https://github.com/grafite-audio/grafite/actions/runs/50657459515)
completed 8/8. The local transcript for the focused gate, not a
separate full local Debug/Release marker, was supplied.
FIR delay 64 frames at both factors; 18 kHz pair response
+0.00261292/+0.00261312 dB (2x/4x), 39 kHz images
-118.088/-119.068 dBc, 21 kHz decimation aliases
-90.9923/-91.0095 dB. Offline reference maximum errors
2x at 8/48 kHz: 1.90886e-8/1.79391e-8;
4x: 1.72136e-8/1.41326e-8. At 48 kHz host, actual folded
3 kHz alias -38.7576/-68.0062 dBc, reductions 17.9804/47.2289 dB
relative to native; fundamentals 0.789847/0.748326.
Small-signal pole gains 0.499998 both, complex errors
2.2299e-6/2.26226e-6. At k=4.5, oscillation
999.921/999.92 Hz, RMS 0.0944701/0.0944708; at k=6,
999.226/999.219 Hz, RMS 0.157312/0.157315.
Native nonlinear numerical outputs unchanged after kernel extraction.
Offline 1x fixed/active 33.8745/31.7832 ns/sample;
2x 86.8636/91.1269 ns/host sample; 4x 178.324/183.791.
Old SVF instrument default/combined 63.674/65.796 ns/sample,
all prior audio metrics unchanged. 4x selected for the example
after review: 29.25 dB further suppression in this diagnostic,
same 64-frame FIR group delay as 2x, about twice the measured
2x cost. This is not a hardware deadline or alias-free claim.
The standalone module default remains 2x. E4d.3b quality accepted
on focused local and complete remote evidence; the next full
local gate is required for the integration candidate.

### E4d.3c.1 ladder instrument integration (software accepted)

Replace only the shipped filter receiver and configuration with
grafite.oversampled_ladder@1.0, factor 4, cutoff 600 Hz,
raw resonance 1, drive 1, smoothing 0.02 s. All graph IDs,
ports, queues and routing remain unchanged (42 modules,
35 ingress queues, 50 musical scalar controls, 24 built-ins).
The musical controller exposes filter.resonance 0..100 percent
mapped linearly to raw k=0..6 (threshold at 66.667 percent),
and filter.drive 0.25..8 ratio. The old filter.q name is rejected;
there is no Q-to-k equivalence. Keep other controls, envelope,
gain and modulation laws unchanged. The FIR delay is 64 host
frames, controls aligned inside the module. The VCA remains
on the immediate host timeline downstream of the filter:
no delay of CC120, no automatic compensation, no guarantee
that the filter's internal self-oscillation state is cleared
by a VCA kill. The subsequent note may encounter residual
filter energy. Reassess articulation and contour in E4d.3c.2.
Native listening and patch refinement remain mandatory.

Preserve prior SVF tests using an explicitly reconstructed
test-only receiver; retain legacy sample equivalence,
linear superposition, analytic SVF response and overload.
New actual session tests check nonlinear signal path,
partition invariance, unchanged oscillator and contour
contracts, strict preset type rejection, explicit migration
example (copy cutoff, select resonance and drive independently),
saved/applied filter targets, direct graph-vs-module comparison
of existing CV connections, tracked pole response, drive
compression and headroom. New daemon controller patch uses
resonance 0, drive 1.25, then changes to raw resonance 3 and
drive 1 at the existing tracking phase. Low-cutoff test
uses 180 Hz rather than 120 Hz to retain a measurable signal
with four poles; attenuation ratio gate remains <0.25, no
threshold/timeouts/capture capacity changes. No generic
preset migration or live recall added. User-facing migration
workflow and broader headroom review remain E4d.3c.3.
Maintainer confirmed all local checks at
872e04f2f2e676cdf43fc81f0320de1e09fb8f92. Focused Release:
oversampled_ladder 0.23 s, subtractive_characterization 1.64 s,
total 1.88 s, ALL INSTRUMENT CHARACTERIZATION CHECKS PASSED.
CI [50659737156](https://github.com/grafite-audio/grafite/actions/runs/50659737156)
8/8 successful. Actual graph-vs-module maximum error zero.
For notes 57/69/81, pole gains at k=0:
0.0624993/0.0624991/0.062499 (expected 0.0625); k=2:
0.124990/0.124989/0.124989 (expected 0.125); k=3:
0.249837/0.249837/0.249836 (expected 0.25).
At 440 and 3520 Hz measured 0.105704/0.000198432 versus
0.105721/0.000198465. Drive 8/1 RMS ratio 6.96964.
Default/combined processing 233.486/230.715 ns per host sample;
combined peak/RMS 0.00534799/0.00197115. Four-source mixer,
filter and output peaks 0.327421/0.1659/0.0125802.
Default peak/RMS 0.00655067/0.00150236; ladder stress/overload
0.0793187/3.96593; historical SVF 0.315493/15.7747 unchanged.
Oversampling spectral and numerical evidence unchanged; 4x
fixed/active 180.687/183.184 ns per host sample. Approximately
1.12 percent of one core's sample-time budget in this offline
measurement at 48 kHz, not a native deadline certification.

### E4d.3c.2–3 combined contours, preset migration and headroom (software accepted)

Combine the remaining filter-related increments at the maintainer's
request. The existing additive contour stays in Hz (0..12000);
cutoff modulation and tracking remain separate octave CVs.
Preserve existing ADSR behavior by default and add two generic
types, grafite.switchable_adsr@1.0 and grafite.release_mode@1.0,
without changing existing module contracts. Both envelopes receive
one shared sample-domain release policy from an event-controlled
mono source. Exact choice codes independent=0 (configured release),
off=1 (fixed 5 ms anti-click release), decay=2 (own decay duration).
The selected duration latches at gate fall after parameter updates;
changes during release do not retime the active ramp. Invalid CV
is neutral. Sustain pedal, retrigger, completion and kill behavior
remain unchanged. The VCA is immediate on CC120; the filter state
is not cleared or delayed to follow it. Independent release remains
the default; no circuit-level Model D equivalence is asserted.
43 modules, 36 ingress queues, 51 musical scalar controls,
26 built-in types. No daemon or SDK change.

Offline application-owned grafite_subtractive_migrate_preset
validates schema-2 presets and target receiver contracts. Explicit
resonance percent and drive required for any legacy SVF entry;
preserve cutoff, discard Q, preserve unrelated compatible entries.
Known legacy ADSR receiver entries retain stage targets and migrate
to switchable_adsr with independent release. A legacy ADSR may now
receive the application's musical retrigger input. No blanket
receiver aliases, no automatic tonal conversion or live recall.
Reject inconsistent receiver metadata, invalid settings and existing
output path; use the standard preset serializer/validator and staged
save in a trusted directory with one writer. Existing current presets
can be validated and copied without conversion settings.

Tests: exact release slopes/completion, invalid codes, same-frame
selection, zero-duration stages, zero-frame processing, partition,
reset, allocation probe; shared graph fan-out and contour extremes;
daemon selects a 50 ms decay release instead of 150 ms independent
release and retains existing timing and acceptance thresholds.
Preset migration covers sparse, malformed and current inputs and
the real CLI, source/output preservation, explicit choices and
target contracts. Prior SVF reference and actual ladder tests
retained. Headroom: at factor 4, each internal stage stays bounded
by 1 (up to roundoff), decimator absolute coefficient sum <3,
envelope <=1, musical master <=0.2, hence conservative output
bound <0.6 within this signal path and controller domain. No limiter,
generic arbitrary master gain or feedback path guarantee.
Exercise cutoff 20/440/18000 Hz, resonance 0/3.8/6 and drive 8
with maximum musical master; retain explicit overload fixture.
Native listening and deadline verification remain open.
On 2026-12-20 the maintainer reported successful local checks after
`1a15a36` (test-only correction of the duplicate registry variable in
`e586b6c`). The supplied verbose macOS Release characterization log
confirms 3/3 tests passed (2.14 s total); no complete local gate transcript
was supplied in this report. CI
[50663590631](https://github.com/grafite-audio/grafite/actions/runs/50663590631)
was verified successful in all eight jobs on `1a15a36`, including both
macOS configurations and Linux ASan/UBSan and TSan.

| Selected Release measurement | Value |
| --- | ---: |
| Independent release amp/filter at 48 kHz | 8640/8640 frames (180/180 ms) |
| Off release amp/filter | 240/240 frames (5/5 ms) |
| Decay release amp/filter | 5760/12000 frames (120/250 ms) |
| Ladder modulation reference max error | 0 |
| Default instrument | 233.603 ns/sample |
| Combined modulation | 236.363 ns/sample |
| Ladder musical-domain stress max peak | 0.198297 |
| Ladder explicit overload peak | 3.96593 |

The migration CLI regression passed, including expected rejection of
existing output files. Timings are offline measurements, not native
real-time guarantees; overload remains possible outside the musical
domain. No new physical hardware tests or assistant build claimed.
E4d.3c.2–3 is accepted for develop on the reported local success and
complete CI. Main remains unchanged. Resume E4d.4 with external audio
and explicitly bounded delayed feedback, retaining the graph DAG;
keep native verification deferred until the consolidated gate.


### E4d.4a external audio path (accepted)

The maintainer approved the split of E4d.4 on 2026-12-21 after an
additional architecture/workflow review. Native audio and physical
MIDI checks remain deferred. Integrate the fifth source using a mono
logical input, explicit generic normalized sample clamp, existing
20 ms gain and 5 ms enable, both default zero/off. Preserve the mixer
scale and prior patch exactly. 47 modules, 38 ingress queues, 53
musical scalar controls, 27 built-in types. Existing sparse presets
remain valid with new defaults; no automatic tonal conversion or
session/protocol schema change.

Native playback supplies preallocated silent input buses by default,
without opening a capture device. Null remains silent. Input source
and capture lifetime are separate from musical enable; actual
capture integration E4d.4b is not implemented. CoreAudio and ALSA
have different capture lifetime contracts; do not assume interchangeability.

E4d.4c design direction: explicit delayed domain boundary routing,
separate from instantaneous DAG edges, read before traversal/write
after all graphs. Initial fixed delay in frames at least the maximum
block size; independent of actual block partition. Develop a bounded
prepared routing contract and declarative validation before integration.
E4d.4d will use a bounded, default-off feedback return from post-VCA,
pre-master audio. No arbitrary graph cycles, scheduler changes,
or feedback state are implemented by this increment.

Regression: shipped graph numeric injected input (including excessive
and nonfinite samples), exact old-patch equality and partition
invariance, scheduled gain and enable, VCA/CC120 silence, preset
round trip, independent client discovery and controls. Native silent
adapter is exercised without opening devices, including invalid/zero
blocks, render batch forwarding and allocation checks. New
subtractive_external test required in ordinary and ASan+UBSan CI.
Assistant isolated macOS source build: 10/10 focused CTest tests
passed in both Debug and Release, Python tool tests 9/9 and Node web
regression passed. Registered inventory 121 tests in both configurations,
all 36 required E3/E4 names present (ordinary and ASan+UBSan lists).
External mixer peak 0.0833333, isolated output peak 0.00185364,
output RMS 0.000812724 in both configurations. The assistant's
subtractive_controller_daemon attempt failed at loopback bind
(Operation not permitted in sandbox), before executing the numerical
experiment; not a pass. The maintainer subsequently reported ALL CHECKS PASSED for the full
macOS gate and 4/4 focused Release tests at `7b88231`. The external
mixer/output peak and RMS above agree exactly with the maintainer's
log. Default/combined processing cost was 233.404/231.28 ns/sample,
ladder modulation reference maximum error 0, musical stress peak
0.198297 and overload peak 3.96593. CI
[50845133053](https://github.com/grafite-audio/grafite/actions/runs/50845133053)
was verified successful in all eight jobs, including both macOS
configurations and Linux ASan+UBSan and TSan. Software accepted.
No physical audio/MIDI or native deadline measurements. Do not
promote main.

### E4d.4b.1 explicit CoreAudio capture (accepted under CI availability policy)

Separate capture and playback streams using the existing CoreAudio
backends; playback remains the only processing clock owner.
The daemon accepts an opt-in machine-local binding to the sole mono
logical input bus. Native playback remains silent at logical inputs
unless capture is explicitly requested. There are no session,
preset, controller, graph or protocol contract changes.
A generic RingBufferInputSink writes complete frames into the
existing SPSC AudioRingBuffer. The daemon-owned bridge uses the
existing linear SRC, bounded drift controller and engine adapter.
Lifecycle, device selection, FIFO sizing, invalid-block and health
policy are specified in GRAFITED_SESSION and architecture/backends.
Continuous ALSA capture is a separate E4d.4b.2 increment.
No delayed graph routing or feedback is yet implemented.

Device-free tests cover exact mono-to-stereo signal transfer through a
prepared graph, priming, varying block sizes, invalid and zero blocks,
overflow without overwrite, underflow and recovery, concurrent FIFO
transfer, capture/playback start and stop failures, watchdog and CLI
override. Both callbacks are included in the replacement-allocation
probe; native_input_bridge is mandatory in ordinary, ASan+UBSan and
TSan CI. Isolated macOS source build: 10/10 focused tests passed
in each of Debug and Release, Python tool tests 9/9 and Node web
regression passed. Both builds register 122 CTest tests, all 37
required ordinary/ASan+UBSan names present. The fixture at 48 kHz
targets 2400 frames (capacity 9600); 0.5 input and 0.5 graph gain
produce 0.25 on both output channels. One deliberately induced
underrun yields 273 missing output frames and one recovery in
both builds. External input mixer peak remains 0.0833333.
Physical capture, device authorization, rate negotiation,
latency, drift on real clocks and acoustic feedback are deferred.
On 2026-12-21 the maintainer reported ALL CHECKS PASSED at
`87eda573e3b583544cb6c2ed3f3a3f09e1a5c35c` and supplied the
10/10 focused macOS Release transcript (5.59 s total), confirming
2400/9600 FIFO target/capacity, 0.25 output, one deliberately induced
underflow (273 missing frames) and one recovery. External mixer peak
0.0833333, output peak 0.00185364 and RMS 0.000812724 match E4d.4a.
The existing simulated +/-100 ppm drift regression reports fixed
occupancy errors +306/-309 frames versus adaptive +50/-50 frames,
corrections +99.70/-99.70 ppm, and no underflows in either case.
These are numerical, not native device, measurements.

Development paused by agreement before E4d.4b.2. At the checkpoint
inspection, CI [50849863044](https://github.com/grafite-audio/grafite/actions/runs/50849863044)
for `87eda57` had five successful Linux jobs (including ASan+UBSan
and TSan), Linux GCC Release still running, and both macOS jobs
queued. Recheck exact job outcomes on resumption; do not treat
unexecuted jobs as passes. Apply the documented runner-availability
policy only once its conditions are met. E4d.4a remains the last
fully accepted software baseline at this inspection. No hardware
or MIDI validation claimed; main remains unchanged.

On resumption, both workflow 50849863044 (implementation) and
[50851815736](https://github.com/grafite-audio/grafite/actions/runs/50851815736)
(document-only `b766725`) had all six Linux jobs successful, including
ASan+UBSan and TSan. The macOS Debug/Release jobs 156943716261 /
156943716271 and 156950555000 / 156950554537 were cancelled with no
recorded steps; individual step lists were empty and logs unavailable
(404). They are missing evidence, not successful tests. Full local
macOS acceptance is recorded above. With no known software failure,
the documented pre-execution runner-availability exception permits
advancing on develop. Last complete green CI remains E4d.4a; no main
promotion.

### E4d.4b.2 continuous ALSA capture (accepted)

Preserve the finite AlsaCapture constructor and one-shot semantics.
Add optional frame limit (nullopt for continuous), atomic delivered
progress and read-phase completion; all other diagnostics after join.
Reuse the existing NativeInputBridge and composite driver, with separate
mono input and stereo output PCM names, exact logical rate, shared
requested sizes and independent applied sizes. Capture is explicit and
default-off; literal unpaced null PCM rejected in the daemon. A recovered
PCM XRUN marks opt-in duplex unhealthy in either direction; existing
playback-only policy is unchanged. No graph, session, preset, SDK or
wire schema changes. The device-free ALSA null test exercises finite
and continuous transfer, progress, stop/join, one-shot lifecycle, and
invalid configuration and exact mono null-PCM FIFO delivery/overflow.
Ordinary Linux and ASan+UBSan inventories require both ALSA streaming
tests. The portable bridge and actual daemon CLI regression remain
mandatory, including binding rejection before a native device is
opened. Isolated macOS source builds: 10/10 focused CTest tests
passed in each of Debug and Release; Python tools 9/9 and Node web
regression passed. Both builds register 122 CTest tests, all 37
portable mandatory names present. Bridge target/capacity 2400/9600,
constant output 0.25, deliberate underflow 273 frames and one
recovery unchanged; external mixer peak remains 0.0833333.
The ALSA-specific source/worker test cannot be compiled or executed
on this macOS host; Linux CI must verify it and the ALSA CLI branch.
The maintainer subsequently confirmed ALL CHECKS PASSED and all ten
focused Release characterization tests passed. Native bridge target/
capacity 2400/9600 frames, constant output 0.25, deliberate underflow
273 frames and one recovery. External mixer peak 0.0833333, output
peak 0.00185364 and RMS 0.000812724. At +/-100 ppm, fixed FIFO error
+306/-309 frames versus adaptive +50/-50 frames; correction
+/-99.70 ppm without underflows. Null-backend instrument smoke was
healthy (no nonfinite or clipped output); connected capture passed.
Workflow [50903286031](https://github.com/grafite-audio/grafite/actions/runs/50903286031)
at `64e0599` passed all eight jobs, including native ALSA regressions
under Linux, sanitizers and both macOS configurations.
Hardware, ALSA plugin behavior on actual devices, physical clock
drift, audio and MIDI remain deferred.

### E4d.4c.1 fixed delayed domain routing (accepted)

Implement a generic explicit delayed graph-boundary route in the
typed execution domain and DomainBuilder. Instantaneous edges retain
the existing acyclic plan; delayed edges (including a self-route)
never introduce same-block dependencies. Fixed integer delay at least
the prepared maximum block size; history read before traversal and
updated after all graphs. Delay is independent of the actual block
partition; no gain, interpolation, normalization, clipping or
automatic compensation. Storage is bounded at setup (256 routes,
1,048,576 history plus scratch samples total). Reset clears history
without allocation. Deterministic fan-in: instantaneous contributors
first, then delayed, each sorted by source graph/port. Duplicate
endpoint pairs across both kinds reject. Routed inputs remain
exclusive. See [runtime contract](architecture/runtime.md) and
[ADR 0007](decisions/0007-explicit-delayed-domain-routes.md).

The new mandatory domain_delayed_routing test covers exact stereo
echoes, self and multi-graph loops, variable/single-sample blocks and
different prepared maxima, canonical fan-in and fan-out, reset/move,
invalid and oversized requests, resource limits, typed build/bus
ownership and nonfinite transport semantics. The processing allocation
probe covers delayed wrap and reset. Release impulse characterization:
79-frame delay, first two echoes 0.5 and 0.25, maximum partition
difference zero in Debug and Release. Isolated macOS builds passed
12/12 focused CTest tests in each configuration (domain, host, typed
builder, session serialization and definition, instrument and daemon
smoke); Python tools 9/9 and Node web regression passed. Both builds
register 123 CTest tests with all 38 portable mandatory CI names.
Delayed routes transport raw samples; feedback gain
and nonfinite protection belong to the subsequent instrument design.
No JSON session changes, instrument topology or controls yet; no
device access. E4d.4c.2 adds declarative session routing; E4d.4d
integrates bounded default-off feedback. The maintainer confirmed the
full local macOS gate and 12/12 focused Release regressions at
`072bd91`, including exact 79-frame delay, echoes 0.5/0.25 and
partition error zero. Existing ladder modulation reference error
remains zero; default/combined offline cost 231.789/228.939 ns per
sample, stress max peak 0.198297 and overload peak 3.96593. External
mixer/output peak/RMS remain 0.0833333/0.00185364/0.000812724.
Workflow [50906865047](https://github.com/grafite-audio/grafite/actions/runs/50906865047)
passed all eight jobs including both macOS configurations and
Linux ASan+UBSan and TSan. Main remains unchanged.

### E4d.4c.2 declarative delayed domain routing (accepted under CI availability policy)

Expose typed delayed links as the optional root array
delayed_audio_connections in experimental schema 2. Use existing
qualified boundary syntax and a required unsigned integer delay_frames.
The reader and writer remain structural; SessionBuilder delegates
semantic routing and budget checks to the prepared domain. Older
strict readers reject files using this field; existing schema-2 files
without it remain unchanged and no migration is needed. Schema-1
migration rejects the new field. The daemon applies its existing
256-route budget to both route kinds together. No new module,
instrument topology, receiver, preset schema or protocol change.

The new session_delayed_routing and grafited_delayed_session tests are
mandatory in ordinary and ASan+UBSan CI. Test a gain-to-gain fixture
with a 79-frame delay, exact first impulse 0.25 and post-event impulse
0.125 (gain event at frame 2), partition error zero including
samplewise blocks and graph reordering. Cover both JSON readers,
canonical omission, edge order, legacy immediate response, strict
numeric/endpoint errors, domain constraints, host reset, preset recall
and daemon null-backend save/reload with applied state and rejection
without overwriting saved files. Use the existing allocation probe;
the JSON path runs solely during setup. Isolated macOS builds passed
20/20 non-HTTP focused CTest tests in Debug and Release, Python tools
9/9 and the Node web regression. Both configurations register 125
CTest tests including all 40 mandatory portable CI names. Two existing
HTTP integration tests (grafited_session_http and
grafited_polyphonic_session_http) failed to start in the restricted
execution environment: local loopback bind denied (Operation not
permitted); the same failure was reproduced with the validated
`072bd91` Release executable, and an independent socket bind probe
was denied. They are not passed tests and require the unrestricted
maintainer gate and CI. The maintainer full local gate and candidate
CI remained pending at that inspection. At maintainer request,
development stopped before E4d.4d.

The maintainer subsequently confirmed the local checks passed and
supplied the 10/10 focused Release transcript on 2026-12-21 at
`02a43dbf9c7a9de32221acf0d659c8955c82574b`, including both HTTP
regressions and daemon save/reload (7.03 s total). The delayed route
and declarative impulse results above agree exactly. On 2026-12-26
the local Debug CTest log (21 Dec, 23:12–23:14 CET) was independently
inspected: 125 registered entries, 124 substantive passes and one
explicit optional Python wheel skip (build tools unavailable), no
failures. The retained Release log contains the ten focused passes;
the maintainer's full local gate confirmation is not a retained full
Release transcript. All 40 portable mandatory test names occur in
the Debug log and both CI inventories agree. The assistant reran
domain_delayed_routing, session_delayed_routing and
processing_allocations directly from the existing Debug and Release
builds: 3/3 in each, with the same exact 79-frame/zero partition-error
measurements. No fresh full build or full CTest gate claimed.

CI [50910960732](https://github.com/grafite-audio/grafite/actions/runs/50910960732)
completed with all six Linux jobs successful (GCC and Clang Debug
and Release, ASan+UBSan and TSan). GCC Release also passed the
mandatory offline Python wheel acceptance step. Both hosted macOS
jobs were cancelled without recorded steps; Release 157155231059,
Debug 157155231233, empty individual step lists and unavailable logs
(404). These are missing results, not successful tests. With local
macOS acceptance and no known software failure, apply the
pre-execution runner-availability policy for ordinary development on
develop. E4d.4c.2 is accepted under that policy; the last complete
green CI remains E4d.4c.1. On resumption the local and remote
develop and main heads matched (`02a43db` and `cdc3979`);
develop was 40 commits ahead and zero behind main, and the local
working tree was clean. No main promotion.

Resume with an E4d.4d design review before implementation: bounded
default-off post-VCA/pre-master return, a dedicated internal graph
feedback boundary (not the native external input), fixed delay and
gain staging, nonfinite protection, block-partition invariance,
sample-accurate kill and re-excitation semantics, compatibility of
default patch/presets/controller, costs and allocations. The
instrument still has 47 modules, 38 ingress queues and 53 musical
controls, with no delayed routes in the shipped session. Hardware
audio/MIDI acceptance remains deferred; the 22 Dec Axiom 49
example was an unexecuted command guide, not validation evidence.

### E4d.4c.2 validation follow-up (2026-12-26)

The subsequent documentation-only checkpoint `96f3727` triggered
CI [51935088301](https://github.com/grafite-audio/grafite/actions/runs/51935088301).
All six Linux jobs and macOS Debug passed. macOS Release job
160572689198 ran the tests but failed subtractive_controller_daemon
at the sources_off measurement with "unexpected runtime state";
the failure report had last_frame=null. The owned daemon terminated
normally with healthy=1, zero late/dropped events, nonfinite values
and output clipping. This is an actual test failure, not runner
unavailability; repair and validate before E4d.4d.

ProcessingClock::snapshot() may legitimately lack a coherent anchor
during publication. The test required a frame in every single
successful status read, so the recorded null anchor is sufficient
to explain its assertion (the old log did not record every state
predicate). Match the established multi-client observation policy:
at most four validated successful status reads, spaced by 2 ms,
only when the anchor is absent. Reject invalid identity/state,
out-of-capacity frames, deadline expiration, transport errors and
polling exhaustion; add state predicates to the failure trace.
No mutation retries, deadline extensions, numerical threshold,
DSP, SDK, session or CI inventory changes. Eight deterministic
unit cases cover this policy, including absence, recovery,
exhaustion, invalid state, transport failure and deadlines.

The assistant's controller unit suite (36/36), tools Python suite
(9/9) and web controller test passed. The revised real-daemon
test also passed once against the existing local Release executable
(no C++ changes), using the null backend, in 27.50 s: 1313280 frames,
109 delivered events, zero late/dropped events, nonfinite values
and output clipping, healthy=1, master gain ratio 2.0. No fresh
full build or full CTest gate claimed. The maintainer full gate
and repeated real-daemon Release checks, plus candidate CI, remain
required. Do not advance functional development while the known
failure remains unresolved. Native audio/MIDI acceptance remains
deferred independently.

The maintainer confirmed the full gate at `18e2771` (125 registered
CTest entries, 124 substantive passes and one optional
python_client_wheel skip in the supplied local output; Python tools
9/9 and Node web passed), focused Release 4/4 (33.55 s), and five
consecutive runs of both real-daemon tests (167.11 s total).
Workflow [51936684329](https://github.com/grafite-audio/grafite/actions/runs/51936684329)
completed with all eight jobs successful, including macOS Release,
macOS Debug, ASan+UBSan and TSan. The required GCC Release wheel
acceptance step passed. The previous known clock failure is resolved
for the software gate; do not claim the locally skipped wheel ran.

### E4d.4d.1 bounded feedback path (candidate)

Integrate a single explicit 512-frame delayed domain self-route
through the voice's internal mono boundaries. The post-VCA,
pre-master send has a normalized finite clamp before history.
Return uses a 20 ms gain (ratio 0..4), normalized finite clamp,
and 5 ms discrete enable; both targets default zero/off. Keep
the existing 1/12 mixer scale; return contribution magnitude <=1/12.
The logical driver buses remain one mono external input and one mono
main output. Fixed frame delay is independent of actual block size
and smaller prepared maxima; no instantaneous DAG cycles, new
built-in types, API, schema or runtime changes. The implementation
uses five existing generic DSP instances; 52 modules, 40 ingress
queues, 55 musical controls, 27 built-in types. The instrument
README records the signal path, gain staging, CC120 and rapid
retrigger history semantics, default-patch and preset compatibility.

The new mandatory subtractive_feedback test exercises the actual
session, exact prior-patch equality (including active external input),
default off, independent master/return, exact delayed sample equation,
scheduled gain/enable, kill, quick retrigger, reset with live history,
session/preset round trip and nonfinite/overload stimulus. The
instrument also runs in processing_allocations with scheduled feedback
and MIDI, history wrap and reset. The old controller can continue
to address unchanged receivers; the new controller requires the two
additional targets. Real-daemon initial patch explicitly writes all
55 controls but retains feedback off; active real-daemon feedback
and combined musical-domain stress characterization are E4d.4d.2.

Both isolated macOS configurations built the five changed C++ test
targets and passed the six focused CTest regressions (including
37 Python controller unit cases): Debug 17.69 s, Release 3.32 s.
Final review strengthened the sample-by-sample ramp formula, oversized
prepared-block rejection, controller rejection of missing feedback
receivers and event-delivery checks in the allocation probe; the four
affected focused tests passed again in each configuration.
Both register 126 entries, with the same 41 mandatory portable names
in ordinary and ASan+UBSan CI. Python tools 9/9 and web regression
passed. New feedback delay 512 frames; partition maximum error 0
(including prepared maximum 1 and 127 and variable blocks);
active output L1 difference 2.15823 and return peak 0.316235.
Deliberate overload: return peak 1, mixer peak 1.69242 (bound 21/12),
output peak 3.8382; these are offline numerical results, not
an acoustic or real-time guarantee. Default external path and
historical ladder numerical characterization are unchanged. Three
interleaved sequential Release characterization runs (after builds)
gave median default/combined costs 235.047/234.858 ns/sample before
and 239.476/238.719 after (about +1.9/+1.6 percent); these are
illustrative offline measurements under the current host load, not a
real-time budget. A separate null/no-MIDI daemon smoke run using the
existing Release binary had one input/output bus, healthy=1 and
zero nonfinite/clipped samples.
The existing validated Release daemon binary (no production C++
changes) passed the revised independent null-backend regression:
1312256 frames, 111 delivered events, no late/dropped events,
nonfinite values or clipping, healthy=1, gain ratio 2.0.
The existing Release binaries also passed the delayed-domain and
declarative-session regressions (79 frames, partition error 0), and
the preset migration CLI passed using the new shipped definition.
No fresh full build, full CTest gate or physical I/O claimed;
maintainer and candidate CI acceptance pending.

The maintainer confirmed the full gate at `2d47e21` on 2026-12-26
(126 registered CTest entries, optional python_client_wheel skipped
in the supplied local output; Python tools 9/9 and Node web passed).
The retained local focused Release CTest log independently contains
12/12 substantive passes, including exact 512-frame/zero partition
error, feedback return and overload peaks matching the above,
subtractive_controller_daemon, allocation probe and declarative
daemon save/reload. Default/combined offline cost 236.88/236.059
ns/sample. Workflow [51948652171](https://github.com/grafite-audio/grafite/actions/runs/51948652171)
passed all eight jobs, including both macOS configurations,
ASan+UBSan and TSan. The required GCC Release wheel acceptance step
passed; no local wheel pass claimed. E4d.4d.1 is software accepted.

### E4d.4d.2 combined characterization and E4d software review (accepted)

Extend the existing mandatory subtractive_feedback test rather than
add another CTest executable. The combined 26 operating points
(24 combinations of cutoff 20/440/18000 Hz, k=0/3.8/4/6, drive
0.25/8, gain 4; nominal cutoff 3000/k=3/drive=1/gain=1; and
a sustained/released cutoff 440/k=6/drive=8/gain=4 case)
exercise all six sources at bounded musical gains, OSC3 fixed/low,
noise/OSC3 modulation mix, both pitch destinations, filter modulation,
tracking, dynamic contour/depth/mix, wheel and bend. At every point:
exact regular/irregular partition equality and delayed-return
equation, finite main/send/return/mix, return <=1 and mixer <=6/12,
master 0.2 with regression peak <0.6, sample-accurate kill and
delayed history drain. The longer 97536-frame case verifies nonzero
early and late natural 180 ms release, then exact silence and history
drain before a new note. The observed max peaks in Debug and Release:
mixer 0.470623, return 1, main 0.191822; sustained output 0.124887,
early/late release tail 0.091618/0.00241542, partition error zero.
These are finite offline trajectories, not a proof over all parameter
settings or native deadlines/acoustic safety.

Extend subtractive_controller_daemon with four stationary windows:
440 Hz sine, cutoff 3000 Hz, resonance 0, drive 4, feedback gain
4/off; enable return (RMS ratio expected 0.55..0.85); level zero with
enable on (restore baseline); restore level 4 and halve master
(RMS ratio 0.5). Verify requested/applied targets, pitch, raw capture
and kill while feedback active. Prior numerical criteria unchanged.
The initial all-55-control patch still uses zero/off feedback.
No daemon, SDK, session, DSP or public contract change.

The previous accepted run's macOS Debug/Release real-daemon test
took 140.18/126.20 s respectively, close to the 150 s experiment
deadline. To avoid expanding deadlines or compromising the additional
coverage, admit the next phase's future events during the preceding
pending capture, with the original lead margin and no mutation
scheduled inside a pending measurement. Finish each pending window
before the next applied-state observation or phase record; flush
before close/shutdown, distinguish planned/completed diagnostics,
and retain all settling guards, measurement lengths, capacity,
watchdog, acceptance bounds, transport and mutation policy. Add a
deterministic scheduling helper test (38 controller unit cases).
This is a test-harness efficiency change, not a production scheduler
or new control-plane batching contract.

Final isolated macOS Debug and Release builds of the changed C++
test passed the two focused CTest regressions each (2.60/0.41 s);
38/38 controller unit cases including the schedule rule. Inventory
unchanged: 126 registered tests, 41 portable mandatory names in each
ordinary and ASan+UBSan CI list. Using the existing validated daemon
binaries (no production source changes), three consecutive Release
and one Debug null-backend tests with the final harness passed in
19.45–19.62 s each, vs 32.57–32.84 s for the initial sequential
28-window candidate. Every run had 121 delivered events, zero
late/dropped/nonfinite/clipped samples, healthy=1, no pending
measurement at shutdown, 926720–935936 captured frames and peak
0.0121644. Feedback active/off RMS ratio 0.67862559–0.67862562,
zero/off 1.0, active master-halved/active 0.49999977–0.49999979.
The existing validated Release binaries also passed the unchanged
processing allocation, instrument, characterization, external,
delayed domain, delayed session, preset migration, null smoke
and declarative daemon save/reload regressions against the candidate
source tree. Python tools 9/9 and Node web passed. No full fresh
build/CTest gate or physical I/O claimed at that stage.

Review: no additional framework primitives, schema or protocol
changes required for Model D functional baseline. E4d now has the
software paths and independent control contract needed for the
first GUI prototype. The consolidated E4d native audio/MIDI and
real-time behavior gate remains unexecuted; the instrument README
adds the deferred input/feedback listening group. Continue to E4e
after candidate software acceptance (null-backend development while
hardware is unavailable), retain native acceptance and E4f review
before any final E4 acceptance or main promotion. GUI toolkit and
visual design, event-loop/SDK ownership and live preset semantics
belong to E4e, not the processing graph. No extra production changes
or GUI dependencies introduced here.

The maintainer subsequently confirmed all checks and supplied the
complete 12/12 focused macOS Release result (25.34 s total,
subtractive_controller_daemon 19.56 s, ALL E4D CHARACTERIZATION
CHECKS PASSED). CI [51951217281](https://github.com/grafite-audio/grafite/actions/runs/51951217281)
at `90728ab` succeeded in all eight jobs. E4d is software accepted.
No physical audio/MIDI, listening or native deadline acceptance is
inferred; main remains at `cdc3979`.

### E4e.1 independent local browser panel (candidate)

Maintainer selected the independent local browser application rather
than an optional native toolkit. The example uses Python's standard
library and the existing public SDK / instrument controller. No
changes to the framework DSP, daemon, session, SDK or protocol.
The private loopback adapter, explicit discovery and instance
selection, ephemeral application capability and single tab lease,
bounded/coalesced unsubmitted scalar control, ordered MIDI edges,
per-page requested/applied state and failure behavior are described
in the [instrument guide](../examples/instruments/subtractive/README.md#independent-local-browser-panel).
No live preset application or native hardware acceptance in this
increment.

Candidate checks: six headless Python tests passed against each of
the existing validated macOS Debug and Release daemon binaries
(unchanged C++ source), exercising bounded admission and coalescing, owner-thread ordering, per-page observations,
note cleanup, indeterminate failure, authorization and lease, and
the real null daemon through the private HTTP adapter. The browser
controller test exercises bounded intent, keyboard source overlap
and control grouping. The existing 38 controller unit tests, nine
Python development tests, and standalone browser regression also
passed. Isolated Release CMake configuration registers 127 CTest
entries and both CI inventory checks list the same 42 portable
mandatory names. In an isolated real macOS browser smoke test
with a null daemon, discovery and explicit connection succeeded,
55 controls were rendered, and a cutoff edit to 1200 Hz yielded
a queued receipt and requested/applied 1200 Hz. No browser console
errors were reported in that smoke. This is not a native audio/MIDI
or real-time test, or a full cross-browser acceptance. Remaining
maintainer full gate and candidate CI evidence pending.

The maintainer subsequently reported a successful local gate and a
working native CoreAudio connection on macOS, with USB Axiom 49
Port 1 as the merged MIDI input. During an initial listening session
the controls appeared functional but the output was quiet and
occasional panel disconnection was reported. The next session did
not reproduce the disconnect. Its supplied daemon log records
14,159,360 frames at 48 kHz, 834 accepted native MIDI events, 2,245
delivered events, zero late/dropped events, nonfinite samples,
output clipping, output mapping errors and HTTP degradation,
peak 0.0317078 (approximately -30 dBFS), healthy=1, and intentional
Ctrl-C shutdown. Native capture was disabled; this is favorable
observational evidence, not an isolated external-input/feedback
listening test or native deadline certification.

E4e.1 CI [51954493277](https://github.com/grafite-audio/grafite/actions/runs/51954493277)
at `bded134`: seven jobs succeeded, including macOS Release and
both sanitizer jobs. The first macOS Debug execution failed in
the unchanged subtractive_controller_daemon startup (local HTTP
transport error, one header timeout); subtractive_panel itself
passed. Subsequent attempts of the Debug job were cancelled.
No pass is inferred for that job, and an executed failure is not
waived as mere runner unavailability. Carry this evidence into
the next candidate CI; E4e.1 is not declared fully CI accepted.

### E4e.2 application patches, diagnostic listening and audition gain (candidate)

Keep one bounded development increment at the application layer:
twelve complete factory patches to isolate sound sources and
modulation/contour/feedback/input behavior; validated import and
recall of a versioned application-specific JSON patch; capture
of all 55 applied musical targets in a single SDK parameter page;
and browser download. This does not change canonical offline
grafite.preset or session contracts. Live recall is an exclusive
panel-worker operation, not a simultaneous daemon batch:
validate all targets and generation before submission, issue
55 ordered scalar admissions with master last, stop at the first
rejection/indeterminate outcome or disconnect, report the admitted
prefix and current control, and never replay or roll back.
Capture rejects incomplete/stale observations or disagreement
between requested and applied state. Shared physical MIDI and
other clients are not frozen. Native input and feedback remain
disabled in their corresponding diagnostic factory patches until
explicitly enabled during listening. No speculative reconnection
or transport changes; retain failure/lease visibility.

Extend the independent controller's musical master maximum from
0.2 to 0.8 (four times the former maximum, +12.04 dB); the master
receiver already allows this ratio, its default remains 0.08,
and it is outside the delayed feedback loop. No DSP, runtime,
schema, SDK or protocol change. In fresh isolated Debug and Release
builds the 26 combined feedback stress points at both gain limits
remain finite, with identical inner signals and zero partition
error. The old combined output peak was 0.191822, the new peak
0.767289; gain scaling checked against the old trajectory. These
are bounded offline cases, not a general output or acoustic limit.
The existing deliberate overload cases are retained.

Isolated Debug and Release: 12/12 panel tests with real unchanged
null-daemon binaries, including 110 scalar admissions for two
recalls, applied-state capture, strict validation, generation,
partial rejection, indeterminate failure, disconnect cancellation
and master 0.8 readback. The 38 controller unit tests, nine Python
development tests, standalone browser and panel Node regressions
passed. Real browser smoke with isolated null backend: factory
Pitch modulation 55/55 admitted, connected afterwards, capture
reported an applied frame and enabled JSON download; downloading a
file through the browser was not exercised. Test the actual
download/import and native listening with the maintainer. Increase
the existing panel integration test's finite timeout to accommodate
additional actual daemon calls (prior macOS CI panel ran 38.27 s
against a 40 s CTest limit); retain all assertions and inventory
(127 macOS CTest entries, 42 mandatory portable tests). Full fresh
maintainer gate and candidate CI pending. No new production
framework code or main promotion. Consolidated native external
input/feedback, isolated listening and E4f review still pending.

The maintainer confirmed the full local macOS Debug/Release and
development gate, all factory patches during native listening and
saving a personal patch without observed issues. The available
local Debug log lists 127 entries including the explicitly skipped
optional wheel; the Release focused log records seven passing
regressions. The maintainer's confirmation covers the full Release
gate whose log was replaced by the focused run. CI
[52116070731](https://github.com/grafite-audio/grafite/actions/runs/52116070731)
at `a4cd2fe` completed seven successful jobs (including macOS Debug
and all six Linux jobs). macOS Release job 161149843536 was cancelled
before any steps; not a pass. The prior macOS Debug transport
failure did not recur in the successful descendant Debug job.
E4e.2 is software accepted under the documented hosted runner
availability policy. The maintainer's listening observations
do not establish native capture, individual feedback measurements,
or real-time deadlines. No promotion of main.

### E4e.3 musical workspace and accessible control presentation (candidate)

The maintainer requested a more elegant, usable panel following
the functional prototype. Keep this visual pass entirely within
the independent browser assets: five local views (oscillators,
mixer with six grouped sources/returns, filter and contours,
modulation and articulation, patches), a single persistent master
control and shared emergency controls, desktop performance dock
and responsive normal-flow layout for narrower/shorter windows.
Use native labeled controls, compact musical units and exact
numeric editing. Positive Hz sliders retain logarithmic scaling;
zero-based time sliders use a cubic presentation scale with exact
endpoints, retaining seconds and direct numeric entry. No new
parameters, duplicated control writers, network requests on view
change, dependencies, daemon or DSP behavior. Diagnostic observations
are opt-in when requested and applied targets agree; pending,
unavailable, out-of-domain and differing observations remain
visible when connected. Daemon status, patch-admission progress
and failures remain accessible independently of view selection.
The connection details collapse after successful connection and
open again on a fault/disconnect. Keep existing adapter/lease,
queue, generation, MIDI and capture/recall behavior.

Candidate evidence: 55 controls rendered exactly once (15
oscillator, 13 mixer, 14 filter/contour, 12 modulation/articulation,
one master), 17 keyboard notes, real browser / null-daemon
connection at 1280x720, 430 px narrow view with no document
horizontal overflow (keyboard may scroll independently). Cutoff
1234 requested/applied, 55/55 factory admissions, applied capture
enabled download, and ordered virtual-note release (note_off
Queued #58). No browser console errors during the functional
smoke. Visual inspection is not complete cross-browser or formal
accessibility acceptance. Node frontend regressions extend coverage
to all 55 known presentation routes, labels, range/unit semantics,
monotonic scales and inversion at 1000 positions, and observation
classification. Both existing Node suites, nine Python development
checks, 38 controller unit cases and 12/12 panel integration tests
against each unchanged validated Debug/Release daemon passed.
Isolated CMake registration remains 127 entries; CI inventory and
C++ unchanged. Do not equate this with the new full local gate.
Native listening and maintainer usability feedback pending;
remaining consolidated physical E4d tests and E4f final review
remain separate. No new framework dependency or main promotion.

### E4e.3 compact instrument design (review candidate)

The maintainer approved the 2026-12-27 original instrument study
and requested the repository's official logo. This increment
supersedes the five-view workspace presentation above, not the
controller, patch or daemon contracts. Remote HEAD before the
increment was `3477e5301a7b8ae3f9ae6590043c635917ff06ca`, main
`cdc3979`. CI [52119846206](https://github.com/grafite-audio/grafite/actions/runs/52119846206)
for that candidate completed all six Linux jobs successfully; macOS
Debug job 161161919624 and Release job 161161919662 were cancelled
without recorded steps, not passes. This is a refinement of the same
E4e.3 candidate, not acceptance of the previous or new candidate.

Render the 55 descriptors once in six logically grouped panels and
the master strip. Use native accessible range/number/choice controls
with rotary drag, fine adjustment and factory-default reset, six
vertical faders, waveform glyphs and three requested-parameter
previews. Times display in milliseconds with unchanged SDK seconds
and cubic scale. The 49-key C2–C6 keyboard uses equal white widths
and 60% black-key width/height, octave shift and hide; retain ordered
panel-held note cleanup and explicit shared commands. Pitch wheel
center is an explicit MIDI command, not physical MIDI readback.
The official SVG is served by an exact static route with same-origin
image policy. No dependencies, controller mappings, session, SDK,
daemon, DSP or CI inventory changes. No fabricated live meter,
filter measurement, voice state or real-time assurance.

Focused checks in an isolated source archive with unchanged local
Debug/Release daemon binaries: 12/12 panel integration tests each,
38 controller unit tests, both Node regressions and nine Python
development cases. Browser/null smoke verified all 55 controls
enabled, 49 keyboard keys and official logo, native number editing
(42 ms -> 0.042 s requested/applied), range choice, mixer enable,
knob drag (0 -> 7.2 semitones) and double-click factory reset, octave
shift, keyboard hide, and default patch 55/55 admissions. At
1600x940 inspected desktop layout and at 430 px verified no document
horizontal overflow with separately scrolling keyboard. No browser
console warnings/errors observed during tested operations. The
frontend regression pins layout coverage, keyboard geometry, drag
scale, unit conversion and preview calculations; adapter tests pin
logo bytes, MIME policy and explicit shipped defaults. Full macOS
Debug/Release gate and candidate CI pending; no new native MIDI/audio
or formal cross-browser/accessibility acceptance. Maintainer
practical review before additional redesign or E4f. Main unchanged.

Follow-up 2026-12-28: remote develop `26447b8` and main `cdc3979`
verified. CI [52133222643](https://github.com/grafite-audio/grafite/actions/runs/52133222643)
completed all eight jobs successfully, including both macOS jobs and both
Linux sanitizer jobs. The maintainer has not reported the full local
Debug/Release gate for the official compact panel. A separate experimental
Claude-generated panel was reviewed statically; the maintainer tried it
with the unchanged daemon in mono only. This is not a test of the proposed
polyphonic engine or acceptance of the official E4e.3 candidate. No code
from the external experiment is integrated. The maintainer agreed to
pursue the separate polyphonic extension described in ROADMAP after the
monophonic baseline gate. Keep E4f and deferred native checks distinct.

The maintainer subsequently reported `ALL CHECKS PASSED` after the
`14da1ed` documentation checkpoint and explicitly authorized proceeding.
E4e.3 software is accepted, with the approved visual direction; no new
consolidated hardware or comprehensive usability acceptance is inferred.
The documentation-only run [52288489051](https://github.com/grafite-audio/grafite/actions/runs/52288489051)
completed all six Linux jobs successfully; macOS Debug 161705869475 and
Release 161705869632 cancelled before any recorded steps. Not passes;
apply the documented runner policy (previous identical software commit
had all eight jobs successful). No main promotion.

### Independent polyphonic subtractive instrument (engine candidate)

Reuse the existing MIDI1 1.0 declarative pool with eight nominal and two
reserve voices, one 41-node independent subtractive child recipe per
physical slot, two ingress queues and 47 shared musical scalar targets.
An offline source generator and checked-in JSON derive the voice from the
unaltered mono session. No change to the compact panel or mono preset
contract; initial polyphony excludes external input, feedback and mono
articulation. The qualified-key mode is opt-in and stable across bus
ordering; legacy local keys remain unchanged. Reject collisions, invalid
modes, oversized keys and schema-1 use. No new processing primitive or
allocation path. Shared patch replay, fixed root-capacity mixing, startup
master 0.08, per-assignment phase reset and deterministic identical noise
seeds are explicit. See SESSION_FORMAT, architecture/session and the
instrument README for the implemented contracts.

Isolated macOS source archive (base `14da1ed`): complete Debug and Release
builds, 129 executed tests passed in each configuration; the optional
`python_client_wheel` skipped in each (not a pass). Nine Python development
tests and both Node frontend regressions passed. The added dotted-key
collision regression was rebuilt and passed in both configurations after
the general suites. Required ordinary and ASan+UBSan CI inventories include
the three new CTest cases; the ordinary inventory also requires the
non-sanitized processing allocation probe. Targeted coverage includes
qualified descriptor metadata/isolation and save/reload through the SDK,
chord superposition, shared patch replay into active/new voices, sustain,
bend, stealing/reserve exhaustion, natural/5 ms release, CC120, arbitrary
block partition and zero C++ allocation/deallocation in processing/reset.

Release characterization: chord superposition and partition maximum
absolute errors both 0; tested peak at master 0.08 for 2/4/8/16 voices
with the combined stress patch and root-capacity mix was respectively
0.0595929/0.0797079/0.107323/0.150547. At master 0.8 the corresponding
peaks were 0.595929/0.797079/1.07323/1.50547 (raw overload is possible).
Unity mix at 0.8 reached 3.03556 for eight and 6.02189 for sixteen voices.
Measured eight-voice stress cost about 2.47 us/sample in this offline run;
not a real-time throughput certification. No limiter, active-voice
normalization or acoustic-safety claim. Candidate CI, maintainer gate
and independent native MIDI/audio verification pending.


Follow-up 2026-12-28: the maintainer confirmed the full local gate and
all six focused polyphonic characterization tests at `7a61032`
(4.32 s focused Release). No controller/native trial yet. The initial
[52291930460](https://github.com/grafite-audio/grafite/actions/runs/52291930460)
CI attempt passed the four ordinary Linux jobs, TSan and macOS Debug;
macOS Release was cancelled and ASan+UBSan failed the pre-existing
`subtractive_panel` real-daemon test (HTTP transport error during a
state observation, followed by the patch-admission wait expiring).
No sanitizer finding was reported in that log. The cause of the
transport failure is not established. The second attempt reran the
failed/missing jobs successfully; the workflow now reports 8/8
successful jobs cumulatively, including Linux ASan+UBSan and macOS
Release. The first-attempt failure remains recorded above.

### Polyphonic subtractive application (candidate)

The approved compact panel recognizes both session identities with
mode-specific descriptors and public SDK addressing; Mono 55 scalars,
Poly 47. External input, feedback and mono articulation remain visible
but disabled in Poly. External capacity is not inferred. Application
patch schema 1 remains the complete mono contract, schema 2 is a
complete Poly patch with explicit mode. Shared recall is sequential
(47 values across modes; report eight skipped/preserved), master last;
capture requires one complete coherent applied page. External and
feedback factory patches require Mono. Use one bounded SDK parameter
page for regular polling instead of four narrow reads, without retrying
failed reads or submissions. This reduces local HTTP connections;
it does not establish the cause of the earlier CI transport failure.

The optional managed panel owns only an explicitly launched subprocess
in a private runtime directory. Start/Apply prepares a private session
copy, selects 1/2/4/8/16 voices, captures settled current targets,
rejects held virtual notes, confirms old mute, stops the exact owned
child and starts a fresh generation with both initial and constructor
master zero. The new host mute must complete before restoring the
master/applying readiness checks. The user must explicitly unmute.
Common values and last captured mono-only values are retained across
mode changes, not live note or wheel state. No native capture is
enabled implicitly. External discovery/connect/detach semantics stay
unchanged; app-managed disconnect/expiry stops only its child.
No C++ DSP, public daemon protocol, canonical session/preset, or
processing-path change. See the [instrument guide](../examples/instruments/subtractive/README.md#optional-managed-voice-configuration).

Isolated macOS Debug and Release full CTest: 129 executed tests passed
in each 130-case configuration, optional Python wheel skipped (not a
pass); both frontend Node regressions and nine Python development
tests passed. The existing required `subtractive_panel` test now
includes 16 cases, including external Poly detach, strict cross-mode
patch round trips, every managed capacity, mute and target readback,
held-note/stale-generation rejection, failed switch cleanup and
separate child process group. Focused Release: eight CTest tests
passed, including the controller daemon, allocation probe and engine
characterization. Browser/null smoke in the approved layout verified
managed eight-voice start then Mono, mute indication, eight disabled
control slots and two disabled factory choices in Poly, zero
mono-only exclusions in Mono, 49 keys, no browser warnings/errors.
A Ctrl-C shutdown smoke initially exposed a reset when the child
shared the panel's foreground process group; the owned child now
starts a separate session, and both Ctrl-C and SIGTERM have real
CLI signal tests. Isolated Apple Clang ASan+UBSan daemon: the baseline
12-case panel test passed once and the expanded 15-case test passed
three consecutive runs; the final 16-case test also passed. macOS
does not support the leak detector in this runtime (initial startup
aborted with that option); these successful local runs use
`detect_leaks=0` and do not replace Linux sanitizer CI. No physical
MIDI/audio, voice-stealing listening or native timing/throughput
validation yet. Maintainer
full local acceptance and CI of this application candidate pending.
A repeat gate during an interrupted executor connection recorded a
timeout for grafited_delayed_session despite its PASS diagnostic;
it was not counted as successful. After reconnecting, a fresh full
Debug and Release gate completed successfully on the final source,
with 129 executed tests passing in each configuration and the
optional Python wheel skipped in both. The nine Python development
tests and both Node regressions also passed.

## Current acceptance

E2c4 closes the cycle covering explicit event capabilities, native and
shared ingress, host mute, scoped emergency/cancellation, generic
applied scalar snapshots, POSIX automatic local authentication and
machine-local host configuration. All local checks for the software
baseline are reported successful by the maintainer. Expected complete
CTest configurations: 90 macOS / 96 ALSA Linux. E2c4a manual discovery
also confirmed after rebuilding the Release binary. No fresh native
hardware or full local transcript claimed by the assistant. The complete closeout CI supersedes incomplete ancestor jobs. E2c3c
[48148502212](https://github.com/grafite-audio/grafite/actions/runs/48148502212)
passed 8/8; E2c4a [48150704762](https://github.com/grafite-audio/grafite/actions/runs/48150704762)
passed 7/8 with macOS Debug cancelled. On 2026-12-12, GitHub comparison
confirmed no changes after `0bfc72bc`, no divergence from main (39
commits ahead), and only Markdown changes after E2c4b. The subsequent acceptance record `d11b3fb0` also passed all eight jobs
and changed only Markdown. With maintainer authorization, main was
fast-forwarded to that exact commit; GitHub confirmed identical branch
heads immediately after promotion. No new local or hardware tests were
performed.

## Closing review

Focused source inspection of host configuration/CLI precedence,
MIDI selector binding, runtime descriptor permissions/lifetime,
discovery reader and existing regression coverage found no new
blocking regression within the documented trusted local model.
Not a full security or RT audit, independent build, or hardware trial.
The following limitations remain relevant:

- Discovery assumes same effective UID trust and a trusted parent
  local filesystem; no remote or per-process isolation. Stale
  descriptors are ignored, not automatically deleted. Browser
  bootstrap and Windows discovery/permission policy remain deferred.
- CoreAudio still uses the default output; explicit device/buffer
  selection, actual UID persistence, physical simultaneous native/
  service MIDI and negotiated ALSA sizes are not established by CI.
- Native Linux MIDI/daemon acceptance, independent hardware clocks,
  XRUN/latency and large-session snapshot performance remain deferred.
- Graph/global Panic, atomic cross-resource operations, admission
  freeze and per-command applied acknowledgements remain pending.
  Scoped emergency and mute are not an acoustic safety guarantee.
- Keep the local safety stash from the interrupted Dropbox
  fast-forward untouched until independently audited.
- No release/tag or history rewrite. Isolate incompatible stabilization
  work on one dedicated branch; main remains the accepted checkpoint.

## Documentation closeout

Restored the original planned target/dependency table in ADR 0006.
Updated dependency and command-flow diagrams, focused regression
matrix, build-directory convention, roadmap and service contracts.
Exact pre-closeout STATUS, DEVELOPMENT and ROADMAP blobs archived
with provenance. The original pre-consolidation archive remains
unchanged. No generated API reference yet; use source for exact type
names. Mermaid source checked structurally; rendered GitHub output
has not been independently inspected. See the archive for previous
documentation checks and detailed acceptance evidence.

## Resume

Read this checkpoint, AGENTS, ROADMAP, ADR 0006 and the relevant
service/control/session references, then inspect actual develop HEAD.
E3f is complete: E3f.1 capture at `f88f03c1`, E3f.2 independent
multi-client numerical proof at `1d81780`, and the E3f.3 documentation
closeout. E3g review and the final local/CI gates are accepted.
The maintainer authorized consolidation in main and ending the
development session on 2026-12-13. Verify actual branch heads before
resuming. E4 is approved; see the current gate at the top of this file.
Use the precomposed daemon session and independent SDK; see ROADMAP.
Keep the existing independent SDK, single processing owner,
precomposed topology and standalone synth contracts.
Read the [client guide](guides/client.md) and public API references.
The maintainer approved the incompatible development transition on
2026-12-13. Read CONTROL_PROTOCOL.md and docs/openapi/control-v2.json.
Preserve the single control owner, dependency-free transport and
standalone synth API. Main is to retain the authorized E3 checkpoint
until the next explicitly authorized promotion. No release or tag.

## Stabilization cycle evidence

The maintainer resumed on 2026-12-12 and authorized E2c4 promotion.
The maintainer accepted the design direction and supplied the S0
benchmark. S1 introduces versioned semantic module contracts; the maintainer
confirmed the full local gate and all eight CI jobs succeeded. S2 names
the existing voice interface and rejects unsupported references, also
for unused templates. S2 local gate and all eight CI jobs succeeded.
S3 switches the normal session and preset codecs to schema 2, converts
the shipped examples and integration fixtures, and adds regression
coverage. Schema 1 is rejected by the normal reader. S3 passed the full
local gate and all eight CI jobs after the zero-major diagnostic fix.
S4 adds explicit schema-1 conversion, a non-overwriting CLI, historical
fixtures and numerical/render equivalence regressions. The maintainer
confirmed the full local gate. S4 CI [48953427489](https://github.com/grafite-audio/grafite/actions/runs/48953427489)
passed all eight jobs.
Expected standalone CTest configurations: 92 macOS / 98 ALSA Linux
(tools enabled).

S5a moved the JSON codec and migration into the static grafite::session
archive depending on header-only grafite::core; SessionBuilder, typed
definitions, file helpers and DSP remain header-only. The maintainer
confirmed the complete local gate, all eight CI jobs succeeded and the
paired Release benchmark completed successfully. S5c accepts this
boundary based on the measurements below. S6 strengthens independent
core-only consumer configuration/build and exercises migration from
an external consumer; it aligns current references and prepares the
closeout. The maintainer confirmed the full S6 local gate and all eight
PR CI jobs succeeded. On 2026-12-12 develop was fast-forwarded from
`749eded1` to `afdc2c2a` (13 commits ahead, zero behind); the remote
comparison confirmed equality. Main remains `d11b3fb0`; no authorization
for another main promotion or branch deletion was requested. No new
native hardware trial was performed. The closeout commit `a6336270` changes only Markdown; its develop push
CI [48967741699](https://github.com/grafite-audio/grafite/actions/runs/48967741699)
passed all eight jobs. PR #2 is closed and merged at `afdc2c2a`.
On resumption, develop was 15 commits ahead of main and zero behind;
the integrated feature branch remained at `afdc2c2a`. The maintainer subsequently authorized consolidation and branch cleanup.
The documentation-only follow-up `7e9de38a` passed develop push CI
[48979884887](https://github.com/grafite-audio/grafite/actions/runs/48979884887).
Main was fast-forwarded to that exact commit with the expected old SHA;
the remote main and develop heads were verified equal. PR #2 remains
closed. The integrated feature branch is safe to remove after checking
its expected head; the connector has no delete-ref operation, so local
Git cleanup was initially pending. At E3b resumption GitHub returned
404 (branch not found) for the integrated remote branch. Local branch
cleanup is independent. No new local build or hardware trial was
performed by the assistant.

## E3a design checkpoint

Source inventory at `a6336270` covered the generic service handler,
SessionRuntime, emergency and applied publication, LocalHttp, discovery,
example client, CMake exports, CI and focused integration tests.
The maintainer accepted the proposed direction. The refined design is
recorded in ADR 0006; implementation, exact budgets, dependency selection
and wire schema remain future gates. E3a changes documentation only.
The maintainer confirmed ALL CHECKS PASSED; E3a push CI
[48981190948](https://github.com/grafite-audio/grafite/actions/runs/48981190948)
succeeded at `544ae718`.

## E3b.1 command extraction (accepted)

Internal SessionControl now owns typed MIDI/parameter submission,
mute and scoped emergency request/state operations; the v1 adapter
maps domain errors and receipts to the existing wire format. No change
to the processing path, scheduling or queue ownership. Status and
discovery serialization and shutdown lifecycle remain in the existing
handler at that checkpoint. Direct session_control and v1 error
regression tests added. The maintainer confirmed ALL CHECKS PASSED;
develop CI [48982866071](https://github.com/grafite-audio/grafite/actions/runs/48982866071)
succeeded at `a6236e9e`.

## E3b.2 complete control extraction (accepted)

SessionControl now also owns status, session/bus/graph/module/queue
and scalar discovery and requested/applied snapshots. Owning internal
DTOs contain no DSP or transport types. A parameter response consumes
one snapshot, copies values, and distinguishes requested targets from
published values. v1 retains ordering, spelling, nulls and response
shape; transport statistics and shutdown remain adapter/lifecycle
responsibilities. The handler no longer receives the runtime or DSP
decorators. Direct tests extend discovery, ownership and snapshot
lifetime coverage; HTTP regressions extend read errors and metadata.
No new test executable, expected 93 macOS / 99 ALSA Linux CTest tests
(tools enabled). The maintainer confirmed ALL CHECKS PASSED; CI
[48983750036](https://github.com/grafite-audio/grafite/actions/runs/48983750036)
succeeded at `a4004643`. No assistant compilation or native trial claimed.

## E3c.1 generation-scoped admission (accepted)

Internal typed command envelope and admission outcome; independent
128-bit POSIX run generation including manual token mode, clock epoch
1 scoped to the one-shot run, strict absolute/ordered arrival scheduling,
actual accepted frame and correction, generation checks for emergency
and mute operations. Minimum lead three maximum blocks; inclusive
horizon ceil(2 * sample_rate) frames relative to a nominal estimate;
existing clock mapping bounds extrapolation to one second. Producer
watermark consulted only on its owner; strict MIDI frame submission
shares existing decode/validation. Existing v1 paths unchanged. New
contract is not reachable over HTTP yet; no retry ledger or wire
negotiation. Direct deterministic tests extend existing executables;
expected CTest count unchanged. The maintainer confirmed ALL CHECKS PASSED;
CI [48988810238](https://github.com/grafite-audio/grafite/actions/runs/48988810238)
succeeded at `06d4db38`. No assistant compilation claimed.

## E3c.2 command stream ledger (accepted)

Run-scoped, server-issued monotonic stream IDs; 32 active streams,
64 retained terminal outcomes per stream, 128-byte symbolic keys,
120-second monotonic idle expiry. All record storage is preallocated.
Generation, stream, sequence and canonical typed payload validation
precede side effects. New well-formed next commands consume their
sequence even on domain rejection; exact retries return the stored
outcome, including rejection. Eviction, close, expiry, conflict, gaps
and ID exhaustion cannot cause reexecution. Unexpected admission
exceptions retain indeterminate outcome and fault the stream for new
commands. Direct tests cover ledger policy, real MIDI cancellation
count, retained errors and independent streams. No new HTTP routes;
expected CTest count remains 93 macOS / 99 ALSA Linux (tools enabled).
No assistant compilation or native trial claimed. Maintainer confirmed
ALL CHECKS PASSED; CI [48993949610](https://github.com/grafite-audio/grafite/actions/runs/48993949610)
succeeded at `dc4cfccf`. E3c is accepted.

## E3d.1 transport comparison (superseded by maintainer decision)

Standalone opt-in Beast and MHD prototypes and a shared loopback harness
under `develop/experiments/transport/`. The isolated Beast probe compiled
and ran on Linux x86_64 with Boost 1.83 and GCC 14.2; measured single-run
results and remaining gaps are recorded in its README. MHD is absent
from the assistant environment and cannot be installed there; MHD probe
is uncompiled. No matched comparison or final dependency selection yet.
No changes to production code, top-level build, CTest or exports.

The maintainer explicitly selected the internal transport instead of a
mandatory third-party HTTP dependency. The comparison gate is superseded;
no installation of Boost or MHD or matched benchmark is required.
CI [48997398132](https://github.com/grafite-audio/grafite/actions/runs/48997398132)
succeeded at `9b361513`. Local experimental validation was not performed.

## E3d.1 internal transport consolidation (accepted)

Reuse LocalHttp single owner and bounded slots. Separate header parsing
from exact body framing; opt-in JSON POST routes only, no production route
enabled yet. 8192-byte header and body caps, strict decimal Content-Length,
no transfer/content encoding, Expect, Upgrade or duplicate headers.
Authenticate headers before waiting for a body; one absolute 250 ms
request deadline and one 1 s response deadline. Strict ASCII target and
header policy. Cap encoded response before concatenation; route-side
bounded serialization remains E3d.2. Extend existing local_http tests
with body parsing, fragmentation, deadline, shutdown and size boundaries.
No third-party dependency, no DSP changes, expected CTest count unchanged.
Maintainer macOS Debug build succeeded at `84c6c4c1`; 92/93 tests
passed, with local_http_resilience failing its absolute accept_calls
assertion after the newly preceding fragmented-body scenario. CI
[49000085156](https://github.com/grafite-audio/grafite/actions/runs/49000085156)
failed. Reset all injected fixture state at each socket scenario and
assert the per-poll accept-attempt delta, retaining the exact budget
check. Production transport unchanged by this correction. Repeat the
full gate; the exact focused CTest name is local_http_resilience.
No assistant compilation claimed. Maintainer confirmed ALL CHECKS PASSED
at `7d2de1d8`; CI [49001936569](https://github.com/grafite-audio/grafite/actions/runs/49001936569)
succeeded.

## E3d.2a wire admission (accepted)

Authenticated v2 capabilities, explicit stream open/close and sequenced
commands on the existing listener. Protocol 1.0 independent of HTTP v2;
exact decimal strings for 64-bit values, strict typed JSON schema checks,
shared private bounded JSON parser with unchanged session limits/errors.
Retained domain outcomes are receipts (202 queued/operation, 200 rejected
or indeterminate); outer errors do not consume a new sequence. Fixed-size
responses, no unbounded resource serialization yet. Extend both existing
session HTTP tests; v1 regression unchanged. E3d.2b must add paginated
reads and complete formal OpenAPI. No assistant compilation claimed.
Maintainer confirmed ALL CHECKS PASSED on 2026-12-13 at `24225cc2`;
CI [49002862419](https://github.com/grafite-audio/grafite/actions/runs/49002862419)
completed successfully in all eight jobs. E3d.2a is accepted.
Development paused at this checkpoint, before E3d.2b.
The documentation checkpoint `31e33c92` also passed CI
[49042494057](https://github.com/grafite-audio/grafite/actions/runs/49042494057),
all eight jobs.

## E3d.2b discovery and state (accepted)

Generation-bound reads on the existing listener; page windows of 16
(default), up to 64; 60 KiB JSON response budget, explicit omission of
metadata over 1024 UTF-8 bytes, full symbolic keys and numeric values.
Snapshot sequence/frame per parameter page, no cross-page pinning.
Complete capability discovery, mute/panic/cancel polling, OpenAPI 3.1.1
JSON and standard-library response schema checks. Existing integration
scenarios exercise all five command types, strict explicit scheduling,
replays, state, paging and v1 regression. Direct control tests exercise
window selection, pre-publication pages and escaped-byte page shortening.
No DSP or mandatory dependency change. Maintainer confirmed ALL CHECKS
PASSED on 2026-12-13 at `bb4c716`; CI [49103633562](https://github.com/grafite-audio/grafite/actions/runs/49103633562)
completed successfully in all eight jobs. No assistant build claimed.

## E3d closing review (legacy decision accepted)

Source and contract review confirms 13 v2 operations, 37 schema
components and 235 local references resolving in OpenAPI JSON; all
ControlError identifiers appear in the error schema. This is a structural
review, not full external OpenAPI validation, fuzzing, RT or security
certification. Before SDK implementation, clarify method mismatch/error
status policy and distinguish the schema checker's UTF-8 byte limit and
uint64 semantic checks from standard JSON Schema constraints.

The maintainer raised the question of retaining HTTP v1 during
pre-release development. Approved on 2026-12-13: retire the generic
session daemon's v1 adapter before E3e. Its legacy unsequenced writes
bypass generation, retry and strict scheduling policy; full-list reads
and duplicated wire encoding impose avoidable maintenance. Retain the
separate standalone synth protocol and WebUI. In-tree generic consumers
are sessionctl.py, discovery/session tests and documented examples;
external consumer usage is not established by the repository audit.

E3d.3 migrates the generic CLI and tests to v2, preserves explicit
graceful shutdown/save and backend/transport diagnostics with a documented
generation-bound lifecycle endpoint and status fields, remove obsolete
adapter-only paths, preserve behavioral coverage and verify retired
routes reject. Do not equate stream close with daemon shutdown or allow
blind retries across generations. Keep protocol 1.0 / HTTP v2 names.
Update OpenAPI, authoritative references and roadmap with the approved
scope. Validate the coherent transition before E3e; do not remove shared
transport helpers, core ingress APIs or standalone synth functionality
merely because their route prefix is v1. No source changes in this review.

## E3d.3 legacy retirement (accepted)

Generic v1 wire adapter removed; authenticated retired routes return 404.
Generation-bound v2 shutdown outside the command ledger; existing graceful
stop/save and diagnostic counters preserved. CLI uses private reusable
local_control.py, paged reads and one-shot sequenced mutation; no automatic
replay. Standalone v1 status/shutdown and WebUI untouched. Integration and
discovery tests migrated, including legacy rejection, wrong method,
stale shutdown, requested/applied targets, MIDI, emergency and saved state.
OpenAPI and current references updated. Direct domain arrival helpers and
checks retained internally pending SDK review, not exposed by HTTP.
Maintainer confirmed ALL CHECKS PASSED at `cd88c2f`; CI
[49107841166](https://github.com/grafite-audio/grafite/actions/runs/49107841166)
succeeded. E3d accepted. No assistant build claimed.

## E3e.1 Python source SDK (accepted)

Independent package under python/grafite_client, standard library only.
Typed command and receipt objects, generation-bound discovery pages,
explicit stream registration/close and immutable pending request with
explicit exact retry; no automatic reconnect or replay. Bounded numeric
loopback HTTP transport with one absolute deadline. Single caller owns
client/stream; no implicit shutdown. Read descriptors remain wire-shaped
mappings at this stage; validate parity and packaging before E3e closure.
Standalone synth remains unchanged through E3; application consolidation
follows E3g, retaining a direct core reference and considering a distinct
orchestrated client. Maintainer confirmed ALL CHECKS PASSED at `81954d3`;
CI [49108996808](https://github.com/grafite-audio/grafite/actions/runs/49108996808)
succeeded.

## E3e.2 independent C++ SDK (accepted)

Optional static grafite::client target, POSIX numeric-loopback HTTP with
absolute deadline, bounded framing, private shared JSON parser, no core
or session link dependency. Typed commands, receipts, descriptors and
pages; move-only stream with retained exact request and explicit retry.
Export in the existing package when enabled; client-only installation,
external consumer gates, Python typed-read parity and CLI integration
remain E3e.3. Scripted socket peer and real-daemon tests added. No
changes to DSP or service. Maintainer confirmed ALL CHECKS PASSED at
`0c1bd85`; CI [49110090759](https://github.com/grafite-audio/grafite/actions/runs/49110090759)
succeeded in all eight jobs.

## E3e.3 packaging and SDK parity (accepted)

GRAFITE_CLIENT_ONLY configures only the client archive (no core/session
or application targets). Client-only CMake package, relocatable exports,
independent installed and source consumers and Python install under
share/grafite/python. Pure Python wheel metadata and CLI entry point;
setuptools/wheel are optional build tools, not runtime dependencies.
Python read DTOs mirror C++ with exact integers, nullable metadata and
immutable pages. POSIX discovery on both clients, token-free public
metadata, validation of uid/mode/no-follow/liveness; explicit endpoint
remains supported. CLI delegates generic v2 operations to SDK, preserves
wire-shaped output and isolated standalone status/shutdown. Obsolete
example local_control/local_discovery helpers removed. New packaging
and discovery gates; offline wheel test required on one CI job and
optional locally if build tooling absent. No daemon/DSP/synth changes.
Initial CI [49112106489](https://github.com/grafite-audio/grafite/actions/runs/49112106489)
passed all six Linux jobs, including mandatory wheel acceptance, but both
macOS jobs failed the copied-source Python import-origin check (temporary
directory path not canonicalized). The maintainer's local gate stopped at
git diff --check because cmake/Install.cmake had a blank line at EOF.
Corrected both issues at `c645f222` without changing SDK behavior.
Maintainer confirmed ALL CHECKS PASSED on 2026-12-13. Corrective CI
[49120501437](https://github.com/grafite-audio/grafite/actions/runs/49120501437)
completed successfully in all eight jobs, including the mandatory
offline wheel acceptance step on Linux GCC Release. No assistant build
or additional hardware test claimed.

## E3e closing review (accepted)

Inspected both public interfaces, client implementation and transport,
discovery trust/lifetime, stream state machine, read DTOs, CLI delegation,
CMake install/export logic and external consumer/wheel regression gates.
No blocking issue identified within the documented synchronous local
contract. Functional parity does not require identical signatures or
exception classes: Python iterates typed pages; C++ exposes explicit
offsets. Python discovery can raise built-in RuntimeError/OSError;
timeout units and bounds differ. Treat these as documented language
differences, not exact error-surface parity. Public API/ABI still
experimental; broader invalid-input normalization and hostile-peer
fuzzing can be reviewed before a stable API freeze. Do not equate
CI sanitizer success with complete security or RT certification.

The client-only test builds an independent producer, verifies installed
header/archive inventory, relocates the prefix and builds source and
installed external consumers with no core/session targets or link
dependencies; the full gate includes real-daemon tests. The Python
wheel test checks pure wheel contents, no Requires-Dist, console entry
point, relocated import and real-daemon behavior. The two independent
client smoke scenarios are not proof of actual intergraph audio
transfer or independent processes cooperating in a single session:
that remains E3f.

Expanded the user-facing [client guide](guides/client.md) into a complete
getting-started and usage guide, with separate
[C++ API reference](api/client-cpp.md) and
[Python API reference](api/client-python.md). Documented install and
source consumption, typed methods/DTOs, stream ownership, exact retry,
uncertain lifecycle, timing and completion semantics, CLI and
troubleshooting. Corrected stale native-exclusive MIDI HTTP status
references; generic v2 returns a retained domain rejection instead.
Reviewed signatures against current public source; new prose snippets
are not independently compiled/executed in this documentation review.
No source, API, tests, package version or wire changes. E3f not started.

## E3e promotion and branch cleanup

On 2026-12-13 the maintainer explicitly authorized consolidation in main
before E3f. GitHub confirmed only main and develop remain remotely;
main `7e9de38a` is an ancestor of develop `e116fb40` (19 commits ahead,
zero behind). The six obsolete local branch tips supplied by the
maintainer are all ancestors of develop: `9e0df30`, `e41884a`,
`55f8bcf`, `76b2a01`, `c4c1150`, `55c418d`. Safe local branch deletion
with git branch -d is appropriate after synchronization; the assistant
has no access to the local worktree or stash. Retain the stash.

The validated software remains `c645f222` (local full gate and CI 8/8).
The E3e closeout `e116fb40` changes only Markdown. Its CI
[49122263286](https://github.com/grafite-audio/grafite/actions/runs/49122263286)
was still in progress at the promotion preflight; no new software changes are included
in this acceptance record. Promote this documentation checkpoint by
fast-forward only, keeping both remote branch heads identical. No force
push, new release, tag, or E3f implementation.

## E3f.1 signal observation (accepted)

Optional null-only raw output capture decorator, fixed 16 MiB sample
budget, contiguous frame-zero prefix, lossless float32 little-endian
export after synchronous stop. No protocol, SDK, session schema or
native backend change. Connected source/effect fixture with reversed
declaration order, explicit independent parameter queues, two mono
outputs and known sine/gain baseline. Add deterministic and threaded
capture checks, daemon capture regression, allocation probe extension
and targeted TSan coverage. Maintainer confirmed ALL CHECKS PASSED on
2026-12-13 at `f88f03c1`. CI [49164838210](https://github.com/grafite-audio/grafite/actions/runs/49164838210)
completed successfully in all eight jobs. No assistant compilation or
native hardware test claimed.

## E3f.2 independent multi-client demonstration (accepted)

Independent C++ source and Python effect controllers use only their
public SDKs. A separate stdlib coordinator launches one daemon and both
processes, checks generation/stream identities, schedules through the
clients and measures frame-aligned raw output after shutdown. Five
baseline/control phases, whole-capture sine and sample-wise transfer
checks, strict receipt frames, and source-client exit before continued
effect control. CTest multi_client_demo exercises the same runnable
example; existing SDK packaging tests remain. No DSP, capture, wire or
SDK changes. Maintainer confirmed ALL CHECKS PASSED on 2026-12-13
at `1d81780bec92376a30c03c5cdb56947af498725c`. Local macOS Debug and
Release each reported 101 passed, zero failed, one optional wheel test
skipped (102 registered). Focused Debug 4/4, focused verbose Release
demo passed in 6.12 s, Python development tests 4/4, web controller PASS,
clean synchronized develop. Full CTest wall times 54.15 s Debug and
55.23 s Release (not a DSP performance benchmark). CI
[49166353399](https://github.com/grafite-audio/grafite/actions/runs/49166353399)
completed successfully in all eight jobs; mandatory offline wheel
acceptance passed on Linux GCC Release. TSan covers selected concurrency
targets including signal_capture, not the multiprocess demo itself.

## E3f.3 numerical evidence and closing review

Maintainer-supplied macOS Release CTest transcript and independent
metrics.json, same validated software `1d81780`, 2026-12-13. Both
runs use the 48 kHz, 512-frame maximum block, 80 Hz sine, two mono buses,
zero gain smoothing and 12000-frame measurement windows (20 periods).
Standalone captured 268288 frames (536576 samples, 5.589333 s of DSP
timeline); verbose CTest captured 278528 frames. Both report maximum
absolute sample error 1.4801896375260526e-08 against the 1e-6 threshold.
Four delivered events, zero late/dropped events, nonfinite samples,
output clipping, output replacement or invalid blocks; healthy=1.
Stream assignment differs: CTest source/effect 2/1, standalone 1/2.
No generation reuse or registration-order dependence assumed.

| Phase | Gain A | Gain B | Standalone RMS A | Standalone RMS B | Measured B/A |
| --- | ---: | ---: | ---: | ---: | ---: |
| Baseline | 0.25 | 1 | 0.176776695 | 0.176776695 | 1 |
| Attenuate effect | 0.25 | 0.5 | 0.176776695 | 0.088388347 | 0.5 |
| Raise source | 0.5 | 0.5 | 0.353553390 | 0.176776695 | 0.5 |
| Zero effect | 0.5 | 0 | 0.353553390 | 0 | 0 |
| Restore effect | 0.5 | 0.25 | 0.353553390 | 0.088388347 | 0.25 |

Both runs report zero RMS and maximum transfer error in all five stable
windows. Standalone source RMS relative error approximately 2.48e-9.
Standalone scheduled transition frames 66150, 127950, 190950, 253350;
all equal 150 modulo 600, and each controlled measurement begins 512
frames after its transition. The final window ends at frame 265862,
within the acquired prefix. The coordinator checks every captured
frame against the expected sine and gain relation, including transitions,
not only window statistics. The source stream explicitly closes and its
process exits before the zero and restore phases; the effect client
then explicitly shuts down the daemon.

Reviewed the private capture's bounds/owner lifetime, float32 export,
controller SDK dependency boundaries, strict frame receipts, independent
process identities, orchestrator cleanup/timeouts and numerical verifier.
The demo uses a single control owner and DSP execution domain, not
concurrent independent engines. Its commands are coordinated and
sequential; it is not a contention or simultaneous admission stress test.
Null-backend observations do not establish native hardware timing,
acoustic output, latency bounds, hard real-time guarantees, client
authorization or live topology changes. No blocking issue found within
E3f's scope. Review based on supplied reports and source inspection;
raw binary samples were not independently reanalyzed or reproduced
by the assistant. Keep raw logs, generation/PID values and capture
files in local diagnostics, not Git. No code change in E3f.3. See
[reproducible example](../examples/multi_client/README.md).
E3g remains the final cross-milestone review and promotion gate.

## E3g cross-milestone review (accepted)

Reviewed E3 against ADR 0006, the current architecture and development
contracts, and the accepted evidence at `1d81780`. E3f.3 documentation
commit `974a7e6` passed CI
[49168083420](https://github.com/grafite-audio/grafite/actions/runs/49168083420)
in all eight jobs. The review inspected the control facade and ledger,
v2 adapter and schema regression, scheduling/watermarks, lifecycle and
publication boundaries, SDK receipt/transport behavior, packaging
exports and independent consumer gates, capture and multiprocess demo.
No blocking production-code regression identified within the trusted
local, fixed-topology, serial execution contract.

| Area | Disposition |
| --- | --- |
| Architecture | Keep core/session/client dependency separation and one repository; no plugin ABI or live topology mutation |
| Admission | Retain generation/epoch identity, bounded exact-retry ledger, strict frame scheduling; no execution acknowledgement inference |
| Transport | Retain bounded loopback HTTP and same-UID discovery; no remote or per-client authorization guarantee |
| SDKs and packaging | Retain independent C++ and Python distribution; no stable ABI or identical language error surface implied |
| Numerical demonstration | Accepted sample-domain routing and scheduling evidence; sequential commands, not contention or hardware validation |
| Verification | Keep full Debug/Release and ASan+UBSan gates, targeted TSan, wheel and consumer tests |

Closing corrections: current architecture diagrams now show implemented
SDKs and diagnostic capture; ADR/roadmap wording and development
regression matrix reflect E3. Require the exact E3 CTest inventory in
normal and ASan+UBSan CI to prevent silent omission when optional
interpreter/target detection fails, and explicitly enable the client.
The multi-client verifier now requires exactly four delivered events
rather than at least four. No production DSP, daemon, SDK, package
export, protocol or session-format change. The maintainer confirmed
ALL CHECKS PASSED on 2026-12-13 at `bb6336bb0b3d1778ccf1f25a0e5e63f7eac33ffb`.
CI [49169656720](https://github.com/grafite-audio/grafite/actions/runs/49169656720)
passed all eight jobs; the required E3 inventory check passed in all six
ordinary jobs and ASan+UBSan, and mandatory offline wheel acceptance
passed in Linux GCC Release. No new local transcript or native hardware
measurements supplied for this final gate. The maintainer explicitly
authorized fast-forward consolidation in main. Pre-promotion comparison
showed main `d246d211` as ancestor of develop `bb6336b`, four ahead
and zero behind. The promotion target adds this Markdown-only acceptance
record; verify actual refs after promotion. No tag, release, history
rewrite, branch deletion or stash operation.

The schema test validates the exercised messages against the supported
OpenAPI JSON Schema subset, not arbitrary schemas or all possible wire
inputs. Deferred: broader hostile-peer fuzzing and error normalization,
native hardware and Windows acceptance, simultaneous client contention,
dynamic ownership/transactions, per-command applied acknowledgements,
plugin ABI and multicore scheduling. These require separate scope and
evidence; do not expand E3g into those milestones. Review is static and
evidence-based, not a new independent build, raw-sample replay, exhaustive
security assessment or real-time certification.

## S0 build-cost baseline

Maintainer-supplied macOS ARM64 Release benchmark at `d11b3fb0`:
Mac17,8, 18 logical CPUs, 24 GiB RAM, Apple Clang 21.0.0, CMake 4.5.1,
four build jobs, fresh archived source tree, one run per measurement.

| Build | Wall s | User CPU s | System CPU s |
| --- | ---: | ---: | ---: |
| Clean | 33.79 | 120.11 | 8.90 |
| No-op | 0.97 | 1.13 | 2.13 |
| Touch session_json.hpp | 12.49 | 37.53 | 2.30 |
| Touch session_definition.hpp | 11.27 | 30.55 | 2.03 |

Binary sizes (bytes): grafited 1064504; grafite_synth 704080;
test_session_definition 900584; test_session_serialization 497112;
test_session_preset 918880; test_module_catalog 260736.
CTest 90/90, 43.73 s. This is measured baseline evidence, not proof of
the benefit of a static session library. Repeat comparable measurements
after the schema stabilization; retain header-only DSP.

## S5 paired build-cost evidence and decision

Maintainer-supplied grafite-s5a-benchmark.log, S4
`28404a769062dc1ebc8fb4a96d4528b9ee148652` vs S5a
`5358a261d9a48e20d440b68282db84cc1e40a46a`. Mac17,8 ARM64,
18 logical CPUs, 24 GiB, Apple Clang 21.0.0, CMake 4.5.1,
Unix Makefiles, Release, four jobs, two paired trials with reversed
order, fresh archived sources. All four CTest runs 92/92.
No new physical hardware tests. S0 is historical context, not a
controlled comparison with S5 due to S1–S4 workload changes.

| Wall seconds | S4 trial 1 / 2 | S5a trial 1 / 2 | S4 mean | S5a mean | Change |
| --- | ---: | ---: | ---: | ---: | ---: |
| B1 clean | 35.92 / 35.09 | 33.19 / 33.39 | 35.505 | 33.29 | -6.2% |
| B2 no-op | 0.93 / 0.92 | 0.95 / 0.90 | 0.925 | 0.925 | 0.0% |
| B3 public JSON header | 15.41 / 15.40 | 14.10 / 14.07 | 15.405 | 14.085 | -8.6% |
| B4 SessionDefinition header | 11.92 / 11.86 | 14.04 / 12.90 | 11.89 | 13.47 | +13.3% |
| B5 private parser | 18.25 / 14.03 | 9.80 / 5.84 | 16.14 | 7.82 | -51.5% |
| B6 installed consumer | 4.86 / 4.80 | 4.09 / 4.13 | 4.83 | 4.11 | -14.9% |
| Full CTest (not DSP benchmark) | 45.35 / 44.65 | 46.64 / 45.97 | 45.00 | 46.305 | +2.9% |

| Binary bytes (identical between trials) | S4 | S5a |
| --- | ---: | ---: |
| grafited | 1066776 | 1130744 |
| grafite_synth | 704080 | 704080 |
| grafite_session_migrate | 444664 | 511592 |
| test_session_definition | 902888 | 971864 |
| test_session_serialization | 533816 | 604120 |
| test_session_preset | 938832 | 988448 |
| test_module_catalog | 278128 | 278128 |
| test_schema_migration | 904728 | 907048 |
| consumer | 883448 | 933320 |
| libgrafite_session.a | n/a | 469280 |

Decision: retain the compiled codec/migration boundary. The modest clean
build gain is below the orienting 10–20% goal, but private implementation
changes and installed consumers benefit consistently. Accept the measured
binary-size increases (e.g. daemon +6.0%, CLI +15.1%) and slower
SessionDefinition rebuilds. B5 still rebuilds in-tree host configuration
users that share the private parser; it is not a single-TU rebuild.
Only two trials on one machine; no statistical or cross-platform speed
guarantee, no DSP performance inference. CTest includes different consumer
work and is not a like-for-like DSP benchmark. Do not extract SessionBuilder
without separate justification and measurements. Keep one repository.
S6 adds packaging regressions after these exact measured commits.

The reproducible command and local output convention are in DEVELOPMENT.
Keep the full raw log locally, not in Git; the numerical summary here
is the rolling acceptance evidence.
