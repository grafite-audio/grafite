# Three-oscillator subtractive instrument

Declarative subtractive instrument, not a feature-complete Model D
emulation. The generic daemon owns the DSP graph. An independent
client controls the prepared parameter buses. E4d.1 uses generic
dynamic oscillators, pitch scaling, articulated MIDI and retriggerable
envelopes without application-specific DSP, transport API or
third-party dependency.

The logical external input and the internal feedback each have two
controls (55 total).
See STATUS for software acceptance evidence.
The deferred physical listening groups below remain mandatory for the
consolidated E4d native gate; software acceptance is not hardware
acceptance. See [STATUS](../../../docs/STATUS.md) and
[ROADMAP](../../../docs/ROADMAP.md).

Three free-running oscillators receive the MIDI pitch multiplied by
individual ratios (range 0..4 in the underlying GainNode, use positive
ratios for musical tuning). Default waveforms are saw, saw, square;
the second oscillator is detuned +7 cents and the third is one octave
below. Master tuning and per-oscillator octave range/fine tuning
are additional neutral-by-default pitch scales. OSC3 can follow the
master-tuned keyboard or use a fixed local frequency before its own
base ratio, octave and fine tuning. Either mode may select the separate
low register (divide by 64); the default is follow/normal. Fixed mode
ignores note pitch, glide, bend and master tune, but not OSC3 tuning.
All transitions preserve oscillator phase.
OSC3 and noise also feed an independent linear modulation mixer
before their audio-path levels/switches. Mix 0 percent selects OSC3,
100 percent selects noise. CC1 (wheel 0..127) scales the mixed signal
by value/127; per-destination depth and enable then control OSC1/2
pitch in semitones (0..12). Both destinations default off. This
modulates the already tuned Hz signal exponentially, with exact
neutrality at zero CV. OSC3 cannot modulate itself; the graph is a DAG.
No automatic DC removal, equal-power law or RMS compensation. Wheel
steps are sample-accurate, not implicitly smoothed; mix/depth use
20 ms ramps and enable uses 5 ms. The mixer sums three
oscillators, a white/pink noise source, a mono logical external
audio input and a delayed internal feedback return, each with a separate
level and smoothed on/off switch. Default oscillators on, noise off, white,
noise level 50 percent (seed 1). Switches do not stop the sources or
change their stored level. The fixed 1/12 scale preserves the previous
patch with noise, external and feedback off. The external input explicitly
clamps finite samples to [-1, 1] and replaces nonfinite samples
with zero before applying its 20 ms gain and 5 ms enable. Both
default zero/off. With feedback off, five unity-level sources have a
mixer bound of 5/12, while five generic receiver gains of 4 can reach
20/12. No automatic RMS compensation or normalization; pink is quieter than white at the
same level. This is input headroom, not a clipping guarantee.
The 4x oversampled nonlinear four-pole ladder receives the filter ADSR
via a depth in Hz. Default cutoff 600 Hz, feedback k=1, drive=1,
20 ms scalar smoothing. The controller's filter.resonance maps
0..100 percent to k=0..6; the small-signal oscillation threshold
is at 66.667 percent (excitation required). Drive 0.25..8 multiplies
external input to the nonlinear junction. The filter is not a
limiter; resonance changes bass gain and may sustain oscillation.
Two FIRs add 64 host frames of group delay (1.333 ms at 48 kHz),
with internal controls delayed by 32 frames. VCA/gate/kill remain
on the host timeline downstream; CC120 silences the output at
the scheduled sample but does not clear filter memory. No global
latency compensation or live factor switch. The standalone
linear, native nonlinear and SVF types remain available.
Its common wheel-weighted modulation path has independent depth
(0..4 octaves, default 1) and enable (default off). Keyboard tracking
adds k*log2(fkey/440), k=0..1 (default 0), independently of the wheel.
Use notes:frequency (including glide and bend), not master or
individual oscillator tuning. The effective cutoff is the base Hz
plus envelope Hz, multiplied by 2^(sum of octave CVs), then clamped
to [5,min(20000,0.45*sample_rate)]. Both new destinations default
neutral; no changes to the legacy SVF or ladder module contracts.
A separate amplitude ADSR feeds the VCA. Both ADSRs receive MIDI gate, kill
and a separate musical retrigger pulse. A shared release mode
source feeds both switchable ADSRs: independent (default, each
configured release), off (5 ms anti-click release), or decay
(each envelope's own decay duration). It latches at gate fall;
changing mode during release never retimes the current ramp.
CC120 still silences the VCA at the event sample, not after
5 ms. The filter can retain energy. Note priority, sustain,
bend and glide use the generic retrigger MIDI note controller.
The output is one logical mono bus; native stereo mapping is an explicit
host binding, not a change to the instrument. The external logical
input receives silence from null and playback-only native drivers;
musical enabling never opens a physical input. E4d.4b.1 adds an
explicit CoreAudio host binding `--audio-input=external`; E4d.4b.2
extends it to ALSA with optional `--input-pcm=NAME` (see
[daemon guide](../../../docs/GRAFITED_SESSION.md#opt-in-alsa-input-experimental)).
Omit it during offline tests. Capture does not enable the musical
source or open its VCA; both the external level and enable remain
zero/off by default. The external signal follows the same ladder and
MIDI-controlled VCA as the oscillators.

### Controlled delayed feedback (E4d.4d.1)

A separate internal mono boundary pair carries post-VCA, pre-master
audio back into the mixer. The send clamp maps nonfinite samples to
zero and bounds the stored sample to [-1, 1]. The existing explicit
delayed domain self-route has 512 frames of history: 10.667 ms at
48 kHz, independent of the actual block partition or any smaller
prepared block size. The delay is a fixed frame count, not a time
control; the rate determines its duration and a prepared maximum above
512 is rejected. This transport delay is separate from the ladder's
64-frame FIR group delay. There is no instantaneous graph cycle.

At return, apply the 20 ms smoothed gain (ratio 0..4, unity at 1),
then another normalized finite clamp, then the 5 ms enable ramp.
The returned sample is bounded by 1 even at maximum gain; the
unchanged 1/12 mixer scale gives it at most 1/12 contribution.
Five unity-level sources plus feedback have a mixer bound of 6/12;
with all five generic gains at 4 the bound is 21/12. Neither is
a bound on the resonant filter or final output. No automatic gain
compensation, acoustic feedback protection or clipping guarantee.
Both feedback targets start at zero/off; the existing default patch
is exactly preserved. Master gain does not change the loop.

The send keeps recording while feedback is disabled; enabling can
return recent output as the switch ramps. CC120 still silences the
VCA and the audible output at the event sample. The history is not
flushed by CC120; the previous send can return for at most 512 frames
after kill if there is no new note. A rapid new note can encounter
delayed history and retained filter energy. Full host reset clears the
history and filter. No change to note kill or global reset semantics.
The internal boundary is not a native input or driver bus and does not
open any device. Older sessions without the route still load; sparse
older presets applied to the shipped definition leave the new targets
at their default zero/off. Presets and saved sessions store targets
and topology, not transient delay history. The new controller requires
the two additional advertised receivers, as with previous increments.

Focused regression:

```sh
ctest --test-dir build-release --no-tests=error --output-on-failure --verbose \
    -R '^(subtractive_feedback|subtractive_external|subtractive_characterization|processing_allocations)$'
```

The test checks the actual send/return equation, exact legacy patch,
sample schedules, kill/retrigger, reset with live history, master
independence, serialization and preset recall, single-sample and
variable blocks and deliberate overload. A full instrument processing
allocation probe includes scheduled feedback changes. E4d.4d.2 adds
combined feedback characterization: 24 points across base cutoff
20/440/18000 Hz, resonance k=0/3.8/4/6, drive 0.25/8 with return
gain 4, plus a nominal unity-return point and a sustained/released
high-resonance case. All six sources participate, the first five at
unity and feedback bounded as above; pitch/filter modulation, tracking,
wheel, bend, contour and mix changes are active. It compares regular
and irregular blocks at every point, checks the exact delayed return,
finite values, mixer headroom, note kill and natural release, and
reports the observed peaks. These are selected operating trajectories,
not global stability or real-time certification. Native listening
remains deferred.

| Parameter input | Keys / units |
| --- | --- |
| tune1, tune2, tune3 | gain (base frequency ratio) |
| master_pitch | cents (master fine tuning) |
| articulation | glide (seconds), priority, glide_mode, retrigger (choices) |
| pitch1, pitch2, pitch3 | range (discrete code 0..5), cents |
| osc3_frequency | mode (follow/fixed), frequency (Hz), range (normal/low) |
| mod_mix | mix (ratio 0..1) |
| pitch_mod_depth1, pitch_mod_depth2 | depth (semitones 0..12) |
| pitch_mod_enable1, pitch_mod_enable2 | enabled (off=0, on=1) |
| osc1, osc2, osc3 | waveform (discrete code 0..7) |
| level1, level2, level3, noise_level, external_level | gain (linear amplitude ratio) |
| enable1, enable2, enable3, enable_noise, enable_external, enable_feedback | enabled (off=0, on=1) |
| feedback_level | gain (linear amplitude ratio 0..4) |
| noise | color (white=0, pink=1) |
| filter | cutoff (Hz), resonance (raw ratio 0..6), drive (ratio 0.25..8) |
| contour | depth (Hz) |
| filter_mod_depth | depth (octaves 0..4) |
| filter_mod_enable | enabled (off=0, on=1) |
| filter_tracking | depth (ratio 0..1) |
| release_mode | mode (independent=0, off=1, decay=2) |
| filter_env, amp_env | attack, decay, release (seconds); sustain (ratio) |
| master | gain (ratio) |

The independent client should convert semitones/cents to positive
frequency ratios and constrain musical gain ranges. The underlying
generic module domains are not the instrument's eventual UI ranges.
Waveforms are independently writable discrete parameters with
5 ms shared-phase crossfades by default. See the DSP reference for
the stable code/key table and pulse DC behavior. Deferred native
audio/MIDI acceptance is tracked in the roadmap.

## Software smoke and focused regression

From the checkout root after configuring and building:

```sh
ctest --test-dir build-release --output-on-failure --no-tests=error \
    -R '^(subtractive_instrument|subtractive_external|subtractive_feedback|grafited_subtractive_smoke)$'
```

For manual silent startup:

```sh
./build-release/grafited --backend=null --no-midi --listen=0 \
    --session=examples/instruments/subtractive/subtractive.session.json
```

Use the independent sessionctl example for discovery and sequenced
commands (see the client guide). This initial test uses the actual
session, compares independent renders with the three isolated mixer
sources, checks a scheduled level change and applied target, validates
silence before note-on and after CC120, and compares 64/512 sample
blocks. The default patch is intentionally quiet. Native listening and the independent instrument controller are
separate gates; no hard real-time claim.

## Optional polyphonic session

`subtractive_poly.session.json` is a separate schema-2 instrument derived
from the shipped mono recipe. `generate_poly_session.py --check` verifies
its source correspondence; run the generator without `--check` after an
intentional mono topology change, then review the generated diff. The
daemon reads the checked-in JSON directly (no Python/runtime conversion).
The original mono session and canonical preset contract remain unchanged.

Eight nominal voices plus two reserve slots are prepared using the existing
MIDI1 1.0 polyphonic composite. Each child has 41 modules: independent
oscillators, noise, modulation, mixer, 4x ladder, envelopes and VCA. The
shared master is the pool's smoothed `master_gain` (applied with the static
voice divisor during summation, not an extra per-voice control). The
startup target remains 0.08; the mix is `root_capacity`. The logical
output is mono. The keyboard and one `parameter_control` queue expose
47 musical parameters: for example `voice:parameters` / `filter.cutoff`,
`amp_env.attack`, `level1.gain`, and `master_gain`. Full applied target
save/reload and graph-specific presets use these addresses.
The old mono addresses and session-specific preset receiver identities
are not interchangeable with these polyphonic addresses. The independent panel maps stable musical names to either schema-2
session and offers an optional managed voice selector (see below).

External input, feedback and mono note priority/glide/retrigger controls
are not present in the polyphonic recipe. Each assigned child is reset,
then initialized with the shared patch. Oscillator phase restarts at
assignment, OSC 3 modulation is per voice and the deterministic noise seed
is the same for every child (simultaneous identical assignments can produce
coherent noise). Velocity and the separate bend/sustain sampled ports are
unused by this recipe; the allocator supplies bent frequency and gate.
The shared release-mode parameter is retained, and CC120 immediately clears
the pool while retaining patch targets. Changing capacity is a session
configuration change, not a live graph mutation.

For a device-free startup, from the repository root:

```sh
./build-release/grafited --backend=null --no-midi --listen=0 --state \
    --session=examples/instruments/subtractive/subtractive_poly.session.json
```

The pool has no limiter or active-count gain normalization. A quiet default
is deliberate. Offline tests compare the three static mix modes and report
peaks at 0.08 and elevated master targets; even root-capacity mixing can
exceed unity at high master with extreme musical settings. Retain the
native host's output protection, begin at a low physical volume and do not
interpret finite offline samples or timing as acoustic/real-time acceptance.
Native hardware acceptance is separate from application-controlled restart.

```sh
ctest --test-dir build-release --no-tests=error --output-on-failure --verbose \
    -R '^(subtractive_poly|subtractive_poly_definition|subtractive_poly_daemon|session_voice_composition|schema_migration|processing_allocations)$' &&
echo "ALL POLYPHONIC CHARACTERIZATION CHECKS PASSED"
```

## Independent local browser panel

E4e is an original functional prototype, separate from the daemon
and standalone synth application. It needs Python 3 and a current
browser; no third-party GUI packages, browser audio or audio devices
are required. From the repository root, start the actual null daemon
in one terminal:

```sh
./build-release/grafited --backend=null --no-midi --listen=0 --state \
    --session=examples/instruments/subtractive/subtractive.session.json
```

In a second terminal:

```sh
PYTHONPATH="$PWD/python" python3 examples/instruments/subtractive/panel.py
```

Open the **complete** URL printed by the application, including its
fragment. Do not share the URL; its ephemeral capability belongs to
this panel process only. Click Attach panel, Discover, explicitly
select the daemon instance, then Connect. Verify the backend shown
is null during software-only checks. The null backend produces no
physical sound. All 55 mono musical controls are represented once in one
responsive workspace: three oscillator rows and OSC 3 pitch source,
six-channel mixer/return, ladder filter, voice, modulation, two
envelopes with shared release policy, and a persistent master
control. The header uses the repository's official SVG logo and
offers factory recall and a Patches drawer for import and applied
capture/save. At smaller viewports the sections flow vertically;
the keyboard can scroll independently. The desktop workspace can
scroll above the persistent keyboard if the window is too short
or diagnostic observations expand the controls. Connect to either shipped
subtractive session: Mono exposes 55 controls, Poly exposes 47.
In Poly, the eight mono-only controls remain visible but disabled.
The externally launched daemon is never reconfigured by the panel;
its voice capacity is not enumerated by the SDK, so only Poly is displayed.

Drag a rotary control vertically (Shift for fine adjustment), use
arrow keys (Shift for fine), enter a precise numeric value, or
double-click the dial to request its shipped factory-default value
(not the last recalled patch). The six mixer gains use vertical
faders and independent on/off controls. Discrete choices use radio
segments or a waveform selector with an illustrative shape glyph.
Positive Hz controls remain logarithmic; seconds use a cubic
control scale with exact zero and are displayed/edited in
milliseconds, converted to seconds for SDK requests. The
controller still owns the ranges, symbolic choices and values.
The filter graph is a continuous-time, small-signal reference
using requested base cutoff, resonance and drive, not measured
response of the oversampled nonlinear ladder. At/above the
continuous-time self-oscillation threshold no reference is drawn.
Envelope previews show requested ADSR shapes with compressed
stage widths and illustrative hold duration, and honor shared
release mode (off uses 5 ms, decay uses that envelope's decay).
They are not real-time measurements or execution acknowledgements.

Enable Diagnostics to show all requested/applied observations,
including raw values where decoding is unavailable, units and frame.
Pending, differing, outside-domain and unavailable observations
remain visible with Diagnostics off while connected. Daemon status
shows the generation, pending queue, receipt and host mute
requested/completed state. Requested / applied state is observed
per SDK page, not an atomic snapshot, and the latest receipt
describes command admission, not application. The connection
section collapses on connection and opens on disconnection/fault;
all connection and patch failures remain visible. MIDI wheel, bend
and sustain widgets are commands, not readback. The default 49-key
keyboard spans C2–C6 inclusive, with 29 equal-width white keys
and 20 black keys centered on the corresponding seams. Octave
buttons transpose the whole range within MIDI note bounds.
Pointer and computer key edges are retained (A W S E D F T G Y H
U J K O L P ; from C4 to E5 at the default octave). Hiding or
transposing releases only panel-held note numbers through the
existing shared MIDI stream, never an implicit CC123/CC120.
The pitch command returns to center on pointer release/cancel,
or keyboard adjustment release; Center is an explicit fallback.
Exclusive native MIDI disables virtual MIDI commands, while
merged service/native MIDI is shared (no per-source note ownership).
The Patches view provides twelve factory patches,
including isolated oscillators, noise, fixed OSC3, pitch and filter
modulation, ladder sweep, contours/release, feedback and external
input. Select a patch in the header and open Patches to read its
intended test, then Recall.
For repeatable listening, release physical and virtual keys, turn
sustain off, wait for the release tails, and lower physical output
volume before recall. Wait for the reported 55/55 or 47/47 admissions and verify requested
and applied controls before playing again. Reset MIDI wheel/bend
manually as needed: patch data do not contain MIDI state. Feedback
and external input diagnostics start disabled; enable deliberately
with a suitable signal source and low listening level.

To save a patch, enter a label, click Capture applied after all
requested values have reached applied state, then Download JSON.
To load it, select the JSON file, inspect its label and master
level, then Recall file. The file format is
`grafite.subtractive.patch` version 1 (complete 55 musical controls,
symbolic enum choices, finite values in controller units, 8 KiB
maximum). Version 2 has an additional `"mode":"poly"` field and
exactly the 47 shared musical controls. Mono capture always writes
version 1; Poly capture always writes version 2. Both formats remain
strict and complete for their respective modes. Cross-mode recall
applies only the common 47 values, reports the eight skipped or
preserved controls, and never fabricates absent values. Feedback
and external-input factory patches are disabled in Poly. This is
an application-specific artifact, **not** a
canonical `grafite.preset` or session. Existing offline preparation,
migration and save/reload contracts are unchanged. No identity,
credentials, MIDI state or history are persisted. The application
validates the full file and connected generation before recall.
The browser preview is advisory; the adapter owns validation.
Capture uses a single complete applied SDK page for that generation,
rejects unavailable or mismatched requested/applied targets, and
does not capture instantaneous smoothed DSP or note state.

Recall is serialized by the panel worker, with master last. It is
not atomic: each receipt confirms admission, not application;
other clients and native MIDI may still act. If any submission
fails, the admitted prefix remains; stop without replay or rollback.
Disconnect cancels remaining unsubmitted targets. Recalling a
patch with panel-held notes is rejected. This is not a shared
note-freeze or automatic mute operation.

For native listening use the documented host output protection and
start at master 0.08 or less with low physical volume. The controller
now offers 0..0.8 (formerly 0..0.2); default 0.08 and feedback
loop gain are unchanged. Raise gradually only as needed. The
26 combined musical-domain feedback stress cases reached peak
0.767289 at the new upper limit, versus 0.191822 at 0.2. This
offline characterization does not guarantee absence of clipping,
real-time stability or safe acoustic level in other combinations.

The browser talks to a private, ephemeral IPv4 loopback adapter
with exact Host and POST Origin, random per-launch capability in
the URL fragment/custom header (not the daemon bearer), no CORS
or cookies, fixed static assets (including the official read-only logo), bounded request body, no external
scripts, one active browser tab lease and no remote listener.
This is a local development application, not protection against
a hostile same-user process; never proxy or port-forward it.
One background worker is the sole SDK and controller owner. Both
UI and worker bound pending commands (64 scalar threshold, 128
total); only adjacent unsubmitted writes to the same scalar may
coalesce. Note edges remain ordered; queue refusal is visible.
The adapter polls observations independently of browser rendering,
and reports domain rejection and uncertain failures. No automatic
reconnection, replay or stream renewal after failure.

Disconnect discards unsubmitted intent and attempts note-off for
admitted panel-held note numbers before closing a healthy stream.
Blur/hidden releases panel key edges; page departure requests
detach, and lease expiration (8 s, checked between HTTP requests)
provides best-effort cleanup if the page stops contacting the app.
A throttled background tab may expire. Multiple sources share MIDI
note numbers, not scoped note ownership; sustain may hold released
notes. Neither disconnect nor closing the panel resets shared
sustain, wheels, host mute, other clients, or the daemon. If a
submission or release is uncertain, no automatic compensating
daemon mutation is attempted on that stream. Inspect the error,
then explicitly rediscover/reconnect; note state can be unresolved.
CC123, CC120 and host mute/unmute are explicit shared operations,
not a per-client panic. Ctrl-C stops the panel application, not
grafited; stop the test daemon separately. No audio/MIDI hardware
or native deadline validation is implied by these checks.


### Optional managed voice configuration

The same panel can explicitly own one private daemon process. This
mode is opt-in; the ordinary independent-client workflow above has
unchanged ownership and never stops another daemon. From the repo root:

```sh
PYTHONPATH="$PWD/python" python3 examples/instruments/subtractive/panel.py \
    --managed --backend=null --voices=8
```

Open the printed URL, attach, select Mono or 2/4/8/16 voices and
click Start. For a native macOS trial (after software validation),
first list the MIDI devices with `./build-release/grafited --list-midi`,
then use the intended index, for example:

```sh
PYTHONPATH="$PWD/python" python3 examples/instruments/subtractive/panel.py \
    --managed --backend=coreaudio --midi-index=0 --voices=8
```

The optional MIDI index creates merged physical/service ingress;
without it the virtual keyboard remains available and physical MIDI
is disabled. Native output maps logical mono to both channels and
explicitly enables output protection. No native input device is
automatically opened; feedback starts disabled in the default patch.
A previously enabled mono-only feedback target can be restored while muted. Linux ALSA accepts an optional `--pcm`;
`--daemon` selects an explicit built executable instead of
`build-release/grafited`.

Use Apply to change the capacity after releasing keys (physical
and virtual) and sustain. The worker refuses a switch with panel-held
notes or an unsettled applied patch. Otherwise it captures the
current complete targets, confirms the old host mute, stops its
owned process and prepares a private session copy for the new
capacity. The constructor and initial master target are zero;
the new host mute must be acknowledged before restoring the saved
master, and all targets must be observed applied before the panel
enables controls. **Every managed start/switch remains muted until
explicit Unmute.** Keep physical volume low. This is not a hot
voice-count change or a real-time throughput guarantee.

Shared targets carry over; the last captured mono-only targets are
retained in memory on a Poly excursion and restored on return to
Mono. Note state, release tails, sustain and wheel state do not
carry over. Normal panel shutdown (Ctrl-C/SIGTERM), disconnecting or lease expiry stops
only its exact owned child; no automatic reconnect/restart or
command replay occurs. A subsequent Start uses the last successful
switch snapshot (initially shipped defaults), not an implicit
last-moment capture on disconnect. Export patches for persistence.
If start or reconfiguration fails, the managed child is stopped
and the panel reports a fault; recover by explicit Start. App
shutdown is bounded with terminate/wait and kill only for the
app's own child. Abrupt uncatchable process termination is not a
managed shutdown guarantee. No session files in the repository are rewritten.
No native device or voice-stealing listening acceptance is implied.

Focused regression:

```sh
ctest --test-dir build-release --no-tests=error --output-on-failure --verbose \
    -R '^(subtractive_panel|subtractive_controller|subtractive_controller_daemon)$' &&
node tests/runtime/subtractive_panel_web.cjs &&
echo "ALL PANEL CHECKS PASSED"
```

## E4a.2 offline characterization

Run from the checkout root:

```sh
ctest --test-dir build-release --output-on-failure --no-tests=error \
    -R '^subtractive_characterization$' --verbose
```

The test loads the shipped JSON for each independent render. It
observes existing mono ports through a test-only output substitution,
without adding a daemon capture API or modifying the shipped graph.
The frequency estimate uses interpolated positive-going crossings
over multiple periods; a pitch tap separately verifies exact
sample-domain note priority, bend and the 960-frame tuning ramp.
ADSR stage boundaries, gate, sustain, kill and filter depth are
checked at specified sample indices. Historical SVF tests reconstruct
that receiver explicitly (including linear superposition, response and
overload). The actual ladder graph is compared with a directly
processed 4x node using observed mixer, envelope and octave CV,
and small-signal tracking and attenuation are checked against the
four-pole transfer. Drive compression and separate ladder stress
and overload fixtures characterize the changed signal path. These
are finite, deterministic operating points, not a proof over all
parameter trajectories or evidence of hardware safety.

## Independent controller

The application imports only the public Python SDK and standard library.
Start the daemon separately using the silent example above, then run
from the checkout root in another terminal (automatic discovery requires
the same effective user and runtime directory):

```sh
unset GRAFITED_TOKEN
PYTHONPATH=python python3 examples/instruments/subtractive/controller.py
```

With a native-owned MIDI queue, scalar controls remain available while
virtual MIDI is disabled. The controller checks session identity and
required resources before opening a stream. Identity is not a hash of
the complete session topology. An independent GUI can reuse the
InstrumentController class without the shell. Select a daemon with
--port or --instance; explicit GRAFITED_TOKEN requires --port.

| Control name | Application units / range |
| --- | --- |
| osc1.tune, osc2.tune, osc3.tune | semitones, -36..24 |
| osc1.level, osc2.level, osc3.level, noise.level, external.level | percent, 0..100 |
| osc1.enabled, osc2.enabled, osc3.enabled, noise.enabled, external.enabled | choice: off, on (0..1) |
| feedback.level | linear ratio, 0..4 (1 = unity) |
| feedback.enabled | choice: off, on (0..1) |
| noise.color | choice: white, pink (0..1) |
| osc3.frequency_mode | choice: follow, fixed (0..1) |
| osc3.frequency | Hz, 0.1..20000 (before OSC3 tuning) |
| osc3.frequency_range | choice: normal, low (0..1; low = 1/64) |
| modulation.mix | percent, 0 OSC3 to 100 noise |
| osc1.modulation_depth, osc2.modulation_depth | semitones_cv, 0..12 (direct depth, not a frequency ratio) |
| osc1.modulation_enabled, osc2.modulation_enabled | choice: off, on (0..1) |
| osc1.waveform, osc2.waveform, osc3.waveform | choice, exact code 0..7 or symbolic key via Python API |
| osc1.range, osc2.range, osc3.range | relative octave register (codes 0..5) |
| osc1.fine, osc2.fine, osc3.fine, master.tune | cent, -100..100 |
| keyboard.glide | seconds, 0..5 |
| keyboard.priority | choice: last, low, high (0..2) |
| keyboard.glide_mode | choice: legato, always (0..1) |
| keyboard.retrigger | choice: legato, note_on, selection (0..2) |
| filter.cutoff | Hz, 20..18000 |
| filter.resonance | percent (resonance_percent), 0..100; raw k=0..6 |
| filter.drive | ratio, 0.25..8 |
| filter.contour | Hz, 0..12000 |
| filter.modulation_depth | octaves, 0..4 |
| filter.modulation_enabled | choice: off, on (0..1) |
| filter.keyboard_tracking | percent, 0..100 |
| contour.release_mode | choice: independent, off, decay (0..2) |
| filter_env.*, amp_env.* | attack/decay/release 0..10 s; sustain 0..100 percent |
| master.gain | linear ratio, 0..0.8 |

These are initial application limits, not DSP limits or a clipping
guarantee. Start native playback at low volume. All three waveforms
are exposed; other unimplemented Model D features are not. The controller
requires exact advertised code/key correspondence and rejects a legacy
session without the new controls before opening a stream.

Example shell commands (one command per line):

```text
controls
state
tune 2 0 7
range 1 16
fine 2 -5
set master.tune 12
waveform 1 triangle
set osc2.waveform 2
set filter.cutoff 900
set osc3.level 25
set osc3.enabled off
set noise.level 50
set noise.color pink
set noise.enabled on
note-on 69
bend 8192
note-off 69
sustain off
kill
quit
```

The CLI reports typed admission outcomes and raw/per-page requested
and applied observations. Equality is not a per-command execution
acknowledgement; applied is a published receiver target, not a smoothed
sample. A ratio outside the musical domain is displayed raw, not
silently clamped. A ratio of zero has no semitone representation.
The Python API also accepts absolute-frame scheduling. Waveform keys are
sine, triangle, saw, square, reverse_saw, wide_pulse, narrow_pulse and
triangle_saw (codes 0..7 respectively). Use waveform OSC KEY in the
shell, set NAME CODE for numeric selection, or waveform()/set() in
Python. State shows symbolic requested/applied targets and numeric
raw codes; applied is not the instantaneous crossfade weight.

Use range OSC FEET (64, 32, 16, 8, 4, 2), fine OSC CENTS and
set master.tune CENTS. Range codes 0..5 correspond to octave offsets
-3..+2 relative to the existing base tune control. All start at 8 ft
(unison); the shipped base tune of oscillator 3 remains -12 semitones,
so its effective initial pitch is 16 ft relative to the MIDI note.
For absolute conventional register labels set base tune to 0 first.
The 64 ft choice is not independent LFO mode. Fine and master offsets
are additive in cents, with 20 ms linear ratio smoothing. Existing
tune OSC SEMITONES [CENTS] and oscN.tune keep their meanings.

Use set keyboard.glide SECONDS, priority last|low|high and
glide-mode legato|always. Default glide is zero, priority last and
mode legato. Glide is linear in Hz, with duration latched on a new
pitch target; bend is independent. Legato mode snaps on detached
attacks, always mode starts from the previous note after the first
attack. Overlaps keep gate high. Use retrigger legato|note_on|selection
to choose whether the selected note's Note On, or also changes of
selected note, restart both envelopes from their current levels.
Default legato preserves the old patch. Gate-low releases and CC120
kill remain independent. A physical MIDI binding does not own the
articulation parameter queue, so the independent controller can still
change it.

Stream registration is lazy; a single stream preserves producer order.
No automatic retry, reconnect or stream renewal after expiry (the
negotiated idle timeout currently is 120 s). A lost registration
response also prevents further registration in that controller.
A rejected receipt is not success; indeterminate/uncertain submissions stop further mutation.
Close abandons unresolved/faulted streams locally and does not shut
down the service or release notes. Explicit note-off and sustain-off
are the caller's responsibility. CC123 respects sustain; CC120 kills
shared notes and envelopes but is not scoped Panic, cancellation, or
a reset of all DSP history. Mute is host-wide. Avoid these shared
operations unless appropriate; no per-client note ownership is implied.
A null-backend test is not a native playback test.

Unit checks: `ctest --test-dir build-release --output-on-failure --no-tests=error -R '^subtractive_controller$'`.
Real-daemon raw signal verification is covered separately below.
See STATUS for actual validation evidence.

## E4b.2 real-daemon numerical regression

The independent consumer runs the shipped JSON without modifying the
topology or module configuration. The test copies only the
public Python SDK and instrument controller, launches its own null
daemon with isolated discovery, and applies a deterministic patch via
all 55 musical controls, including enabling the external path with
a silent null input and explicitly setting zero/off initial feedback.
Later it activates the internal return, zeros its level with the
switch on, restores the level and halves master, then kills the note
with feedback still active. A lower note pressed after the high
note must not steal it under high priority. The final sine phase also checks
combined octave, base tune, master and fine tuning. An isolated oscillator changes from
square to sine; coherent windows at 440 Hz check suppression of the
third harmonic without adding a measurement window. The final sine
phase also repeats the selected note at half sustain and verifies the
renewed attack via local RMS. Only the test harness issues
explicit service shutdown, after the controller has closed its stream.

Run the CTest regression, or retain the raw mono capture and metrics:

```sh
ctest --test-dir build-release --no-tests=error --output-on-failure \
    -R '^subtractive_controller_daemon$' --verbose

mkdir -p develop/output/diagnostics
python3 -I tests/instruments/subtractive_controller_daemon.py \
    --daemon build-release/grafited \
    --output-dir develop/output/diagnostics/subtractive-e4b2
```

Choose a new output directory for each retained run. CTest uses a
temporary directory instead. The report records receipt sequence,
scheduled frame, per-page applied observations, phase windows,
frequency, RMS and peak, plus final daemon diagnostics. The capture is
a bounded frame-zero prefix (60 s capacity, mono float32, 11.52 MB).
All measurements are indexed by actual DSP frames, not wall-clock
sleep intervals. The isolated square oscillator avoids ambiguous
pitch estimation from a detuned oscillator mix.

| Stable phase | Expected result |
| --- | --- |
| Initial patch, no notes | Silence |
| A4, OSC3 one octave below | 220 Hz |
| Master gain 0.04 to 0.08 | RMS ratio 2 |
| OSC3 level 100 to 50 percent | RMS ratio 0.5 |
| OSC3 at unison | 440 Hz |
| Cutoff 3000 to 180 Hz | RMS ratio below 0.25 (four-pole attenuation) |
| Restored cutoff, full upward bend | 493.883 Hz |
| Pedal down, key released | Held pitch and RMS |
| Pedal up | Silence after release |
| Reattack, bend centered | 440 Hz |
| White and pink noise only | Finite nonzero noise; broad filtered RMS ratio |
| Noise and oscillators switched off | Silence after settling |
| Fixed OSC3 with independent frequency, new note and bend | 640 Hz |
| Fixed OSC3 low register | 10 Hz |
| OSC3 muted, OSC1 at A4, CC1=127, square modulation ±12 semitones | 220 and 880 Hz plateaus |
| CC1=0 | 440 Hz |
| Full keyboard tracking at A4 and A5, base cutoff 440 Hz | Equal RMS |
| Filter modulation, square ±2 octaves | RMS contrast >5 |
| CC1=0, tracking A4 | Restore A4 RMS |
| Sine 440 Hz, cutoff 3000 Hz, resonance 0, drive 4, return gain 4 with switch off | Feedback baseline |
| Return enabled | Same pitch; RMS ratio 0.55..0.85 relative to off |
| Return level zero, switch still on | Restore baseline RMS |
| Return level 4, master halved | RMS ratio 0.5 relative to active feedback |
| CC120 with active return and client close | Silence; daemon remains alive |

Frequency tolerance is 0.25 Hz; gain and sustained RMS ratios must
agree within 1 percent. The feedback attenuation interval is specific
to the tested sine, delay and filter settings, not a rule that feedback
always reduces RMS. Stationary pitch/gain/silence windows are
12000 frames (0.25 s); noise, 10 Hz low-frequency, pitch plateaus
and filter-modulation contrast use 24000 frames (0.5 s). The
12000-frame settling guard is unchanged; the CC120 window starts
exactly at the admitted frame. Every raw sample must be finite and bounded;
all samples before the first Note On and from CC120 onward must be
zero. Pedal release must produce a nonzero tail followed by silence;
CC120 must interrupt a nonzero signal. This is a deterministic
application/control-path proof at
selected operating points, not comprehensive DSP characterization,
physical MIDI validation or acoustic/latency certification. The
null-only capture is pre-mute and pre-protection. These thresholds
are acceptance criteria, not measurements until the test runs.

### Stabilization diagnostics (E4b.3)

The same numerical criteria apply. The test records bounded
recent status timing, clock anchor, phase and HTTP counters, and enables
existing daemon state logs. Successful metrics include timing observations.
On failure, the harness attempts graceful stop of its own child without
another HTTP request, emits diagnostic JSON to stderr, and writes
failure.json in the output directory if possible. No automatic retry or
new transport behavior. See DEVELOPMENT for repeated regression checks.

The timing follow-up allows up to 150 s overall for control/measurement,
with a ten-second no-observed-progress watchdog and rejection of clock
regression. The daemon lifetime and CTest ceiling are 170 and 190 s.
These are wall-clock limits; the 60 s DSP capture capacity,
numerical thresholds and full-prefix checks are unchanged.
HTTP errors are not retried. To accommodate the additional feedback
phases without expanding the deadlines, the harness can admit commands
during a pending capture window only for frames at or beyond its end,
with the original lead margin. It still waits for each complete window
before the next applied-state observation or phase record, and before
close/shutdown. See STATUS for hosted runner and local numerical
evidence.

## Native output preparation (E4c.1)

The session still exposes one logical mono output. For native
playback the generic host must explicitly duplicate channel zero:

```sh
./build-release/grafited --backend=coreaudio --no-midi --listen=8765 \
    --output-map=0,0 \
    --session=examples/instruments/subtractive/subtractive.session.json
```

The same host mapping works with ALSA. The controller's status command
reports the discovered logical output separately from backend status.
Neither discovery nor the software tests establish device operation.
Use low speaker volume; actual playback and note lifecycle are E4c.2,
physical MIDI is E4c.3. See STATUS for acceptance.

Software regression: `output_channel_router`, `subtractive_instrument`,
`subtractive_controller` and `processing_allocations` (where available).

## Native CoreAudio listening (E4c.2 manual acceptance)

Use the Release build already validated by the software gate. Select a
known stereo output in macOS Sound settings and start at low physical
volume. Avoid Bluetooth if evaluating audible response to commands;
no physical latency claim is made. Stop other test instances first.
From the checkout root, terminal A:

```sh
unset GRAFITED_TOKEN
mkdir -p develop/output/diagnostics &&
run_dir=$(mktemp -d develop/output/diagnostics/e4c2.XXXXXX) &&
printf 'Diagnostics: %s\n' "$run_dir" &&
(
    set -o pipefail
    ./build-release/grafited --backend=coreaudio --no-midi --listen=8765 \
        --output-map=0,0 --output-protection=on --seconds=600 --state \
        --session=examples/instruments/subtractive/subtractive.session.json \
        2>&1 | tee "$run_dir/daemon.log"
) && echo "NATIVE DAEMON EXIT 0"
```

Use port 8765 for manual native tests to keep the launch and client
commands reusable. Stop other test instances first; if that port is
occupied, explicitly select another port in both commands. Automated
tests retain ephemeral ports for isolation.
Wait for the ready and http=127.0.0.1:8765 lines and advancing
session_frame values. The finite duration bounds the session; if it
expires before completion, stop the test and start a fresh run.
In terminal B, from the checkout root, unset GRAFITED_TOKEN and run:

```sh
PYTHONPATH=python python3 examples/instruments/subtractive/controller.py \
    --port 8765 shell
```

Run the following groups interactively, allowing time to hear each
change (do not paste a whole group at once). Check admission outcomes
and status. The controller does not implicitly release notes or
retry ambiguous commands.

- status: backend coreaudio, one logical mono output, keyboard
  source service, midi_writable true, advancing clock.
- set master.gain 0.04; note-on 69; note-off 69: audible attack,
  release tail and silence. Adjust physical volume conservatively;
  if too quiet, gradually raise master.gain to 0.08 or 0.12 while
  checking output level and stopped diagnostics. No clipping guarantee.
- note-on 60; note-on 67; note-off 67; note-off 60: last-note
  priority, legato fallback to C4, release to silence.
- note-on 69; bend 16383; bend 8192; note-off 69: approximately
  two-semitone upward bend and return.
- sustain on; note-on 64; note-off 64; sustain off: retained
  note while pedal is on, then release to silence.
- note-on 57; set filter.cutoff 3000; set filter.cutoff 150;
  set filter.cutoff 600; set osc2.level 0; set osc2.level 55;
  note-off 57: audible spectral changes and oscillator mix change.
- note-on 69; mute; status (wait for completed_muted=true);
  unmute; status (wait for completed_muted=false); kill:
  silence, restoration of the held note, then abrupt silence.
- sustain off; bend 8192; all-notes-off; kill; status; quit:
  confirm silence and clean stream close. Do not leave active notes
  or pedal on. If any command outcome is uncertain, do not repeat it;
  stop the daemon locally rather than attempting speculative cleanup.

After quitting the controller, request shutdown in terminal B:

```sh
python3 examples/session/sessionctl.py --port 8765 shutdown
```

Terminal A must stop with exit zero. Inspect the final HTTP and
processing diagnostics, including output_mapping_invalid_blocks=0,
healthy=1, http_degraded=0, finite nonzero peak, events_dropped=0,
nonfinite=0, output_nonfinite_replaced=0, output_clipped=0,
mute_invalid_blocks=0, output_invalid_blocks=0 and mute_pending=0.
Expect no late events or HTTP errors; investigate deviations.
Check the requested audible behavior including no stuck notes,
unexpected clicks, dropouts or persistent noise. If playback is
uncomfortable or abnormal, lower volume and stop the process
(Ctrl-C or SIGTERM); a failed/aborted trial is not acceptance.
Record device, output setting, observations and the final log.
This is native listening/functional validation, not a physical
latency, channel-isolation, callback-gap or hard-real-time benchmark.

## E4d.1b.2 native waveform listening (deferred to consolidated E4d gate)

After the full software gate, use the same fixed loopback port 8765,
600 s duration, protected stereo mapping 0,0 and ignored diagnostics
directory as above. With a physical keyboard, enumerate sources using
grafited --list-midi. If it is index 0 as in E4c.3, replace --no-midi
with --midi-source=keyboard:0 (do not use both). Verify the actual index
before launch; virtual MIDI remains an alternative. Keep a low
physical output volume and master.gain 0.08 or less initially.

In the controller, check controls/state, then isolate oscillator 1:
set osc1.level 75, set osc2.level 0, set osc3.level 0.
Hold a note on the physical keyboard (or use note-on 69 in virtual
mode). Try waveform 1 sine, triangle, saw, square, reverse_saw,
wide_pulse, narrow_pulse, triangle_saw as separate commands. Check
pitch/phase behavior by ear (not a phase measurement), timbre changes,
no unexpected click, dropout or stuck note. Repeat isolation and
selection for oscillators 2 and 3. Check symbolic and raw state;
try set osc1.waveform 2.5 and waveform 1 invalid, which must be
rejected by the controller before submission. Restore saw, saw,
square and levels 75,55,25; release keys and sustain, center bend.
In virtual mode send kill if needed; exclusive physical ownership
does not permit virtual MIDI kill. Exit with quit and request
shutdown on port 8765. Retain the final daemon log and exit marker.
No acoustic latency, phase-continuity or hard-real-time measurement
is claimed from listening. The fixed port is a manual convention,
not a changed runtime default.

For the E4d.1c listening group (also deferred), select a sustained
note, isolate each oscillator, set its base tune to zero and step
through range OSC 64, 32, 16, 8, 4, 2 individually. Confirm octave
intervals and independent fine +/-100 cent and global master +/-100
cent. Restore range 8, fine 0, master.tune 0 and base tunes 0,+7 cent,
-12 semitones. Avoid high MIDI notes in the highest registers:
above-Nyquist frequencies are deliberately silent. Record audible
observations, not measured pitch accuracy. Numerical frequency
accuracy is covered by the software characterization.

For the E4d.1d.1 deferred listening group: isolate an oscillator,
set keyboard.glide 0.15, glide-mode legato and priority last. Play
overlapping notes across an octave and release the newest first.
Compare detached notes in legato and always modes, then priority
low/high while holding two or three keys; exercise sustain and bend.
Restore keyboard.glide 0, priority last, glide-mode legato. Confirm
no stuck notes. Pitch trajectories and duration are tested
numerically; listening is not a calibrated latency measurement.

For the E4d.1d.2 deferred listening group: set keyboard.glide 0,
priority last, set amp_env.attack 0.1, set amp_env.decay 0.15,
set amp_env.sustain 40. Compare retrigger legato, note_on and
selection while playing overlaps and releasing to the previous
note. Repeat with low/high priority, sustain and repeated notes;
non-selected presses should not retrigger. Confirm ordinary
release and separate CC120 behavior (virtual mode only for client
kill). Restore retrigger legato, the shipped envelope defaults,
and release all notes. Listening cannot prove sample accuracy;
the software regressions test the exact pulse and envelope timing.

## E4d.2b native source listening (deferred)

At low playback volume, set osc1.enabled, osc2.enabled and osc3.enabled
individually off/on; verify that the stored levels do not change.
With oscillators off, set noise.level 50, noise.enabled on, then
noise.color white or pink while holding a note. Verify the color change,
level adjustment while off, and silence after all sources are off and
the filter settles. Restore noise.enabled off, noise.color white,
noise.level 50 and all three oscillators on. This is part of the future
consolidated E4d hardware gate, not evidence of physical validation.

## E4d.2c native independent frequency (deferred)

With other sources disabled and OSC3 audible at low volume, set
osc3.frequency_mode fixed and osc3.frequency 640. Change notes and bend:
OSC3 pitch should not follow them. Test osc3.frequency_range low and
normal, including follow mode; restore follow/normal afterward.
OSC3 tune/range/fine remain active in both modes. Very low oscillation
may be below the audible or speaker passband; use the numerical tests
for frequency verification. Native evidence remains pending.

## E4d.2d native pitch modulation (deferred)

At low listening volume isolate OSC1 or OSC2, set OSC3 fixed/low
and disable its audible path. Select a sine or triangle modulation
waveform. Set modulation.mix 0, osc1.modulation_depth 2 and
osc1.modulation_enabled on; wheel 0 and wheel 127 send MIDI CC1
from the service keyboard (or use the physical wheel with native
MIDI). Verify neutral pitch with the wheel down, increasing vibrato
with wheel up, and independent destination control. Change mix to
100 for noise and vary noise.color, keeping its audible path off.
Restore both destination enables off and wheel zero. Live wheel is
not a preset scalar. Native listening remains mandatory and pending.

## Historical E4d.2e/f SVF compatibility and native checks (deferred)

The application provides an offline preset migrator. Build with
GRAFITE_BUILD_EXAMPLES=ON and run from the checkout root:

```bash
build-release/grafite_subtractive_migrate_preset \
    examples/instruments/subtractive/subtractive.session.json \
    old.preset.json new.preset.json 25 1.5
```

The last two arguments explicitly select resonance percent (0..100,
raw k=0..6) and drive (0.25..8). They are required for legacy SVF
entries, even Q-only presets, and must be omitted when none are
present. Cutoff is retained; old Q is discarded rather than mapped.
Compatible older ADSR parameters retain their values and are migrated
to the new switchable receiver with shared independent release.
Old plain ADSR entries may now receive musical retrigger. Other
compatible entries are preserved. The standard validator checks
the entire resulting sparse overlay against the supplied current
subtractive session. Schema 2 only; no live recall or tonal
equivalence implied. Output must be a new file, in a trusted
directory with one writer. Source and existing files are not changed
by ordinary use. A current preset can be validated/copied by omitting
the last two arguments.

To audition the new switch with a connected controller, set
contour.release_mode independent, then off and decay; compare
note-off and pedal-up with deliberately different decay and release
times. Test switching during a tail (no retiming) and CC120
(immediate output silence).
For native review of the ladder, begin at conservative output level,
compare drive 1 with higher drive, then sweep resonance below and
above the theoretical threshold with the VCA open. Verify wheel and
tracking, decay/release and sample-domain kill behavior separately.
Keep the physical output volume low and use host mute if needed.

Earlier sessions with grafite.svf@1.0 are unchanged. The earlier E4d.2
instrument used grafite.modulated_svf@1.0, which retains cutoff and Q
parameter keys, units and bounds but is deliberately a different
receiver type. Generic with_preset rejects old cutoff/Q entries on
the new receiver. To explicitly migrate a known older subtractive
preset, copy it and change only type from grafite.svf to
grafite.modulated_svf for the entries with input/module filter,
port parameters, contract_version 1.0 and parameter cutoff (Hz)
or q (ratio). Revalidate via the normal preset validator and apply
against a fresh default session so omitted new controls stay neutral.
Do not globally substitute unrelated types. The integration test
covered this historical migration; use the application utility above
for the current ladder and switchable ADSR session.

Isolate a sine carrier, keep OSC3 fixed/low and its audio disabled.
Set filter.modulation_depth 2, filter.modulation_enabled on,
modulation.mix 0 and move the wheel from 0 to 127. Listen for
cutoff movement without pitch modulation (both pitch enables off).
With wheel zero, compare filter.keyboard_tracking 0, 33.333, 66.667
and 100 across octaves; full tracking follows the MIDI pitch including
bend and glide. Verify interaction with the contour and both pitch
destinations, then restore tracking 0, filter modulation off and wheel
zero. Start at low volume; resonance and time-varying cutoff may
amplify the signal. Native listening remains mandatory and pending.

The filter_modulation test reports offline kernel ns/sample for
legacy, neutral and active octave CV. subtractive_characterization
also reports prepared instrument processing ns/sample for default
and combined modulation. These are descriptive local measurements,
not native callback deadline or worst-case guarantees.

## E4d.4 consolidated native input and feedback listening (deferred)

This is part of the one consolidated E4d hardware gate, not evidence
that physical checks have run. Use the documented native output and
explicit opt-in input binding where applicable; keep physical volume
low and avoid an uncontrolled acoustic loop. Start with feedback
zero/off and external input zero/off. Verify playback and physical
MIDI in that baseline before changing source controls.

- Supply a known external line signal with appropriate device gain,
  and verify independent gain/enable, filter and envelope response,
  silence with no note, and capture bridge diagnostics. Do not
  conflate a connected input device with an enabled musical source.
- Turn external input off; with a sustained isolated oscillator at
  low master level, gradually raise feedback.level from zero while
  comparing feedback.enabled off/on. Compare cutoff, resonance and
  drive settings, and verify that master changes listening level
  independently of the loop. Then repeat with external and modulation
  sources enabled conservatively.
- Check normal note release, quick retrigger, sustain/pedal release,
  CC120 and host mute. Confirm immediate VCA silence on CC120;
  retained filter/history on a quick retrigger is intentional.
  Check device underrun/overrun, nonfinite/replacement and clipping
  diagnostics and actual callback/timing behavior; do not infer them
  from offline peak or timing numbers. Restore feedback zero/off
  and external zero/off after the trial.

Record device/OS, rate, block size, native binding, MIDI source,
patch/settings and observed measurements separately from software CI.
