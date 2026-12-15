# Three-oscillator subtractive instrument

E4a.1 interim declarative prototype, not a feature-complete Model D
emulation. The generic daemon owns the DSP graph. An independent
client controls the prepared parameter buses. No new DSP types,
transport API or third-party dependency is needed for this stage.

Three free-running oscillators receive the MIDI pitch multiplied by
individual ratios (range 0..4 in the underlying GainNode, use positive
ratios for musical tuning). Default waveforms are saw, saw, square;
the second oscillator is detuned +7 cents and the third is one octave
below. The mixer sums three independently smoothed levels with fixed
1/12 scaling (three receiver gains of up to 4). This is input
headroom, not a guarantee against resonant amplification or clipping.
A low-pass SVF receives the filter ADSR via a depth in Hz. A separate
amplitude ADSR feeds the VCA. Both ADSRs receive MIDI gate and kill.
Last-note priority, sustain and bend use the existing MIDI controller.
The output is one mono bus; physical channel mapping is a native gate.

| Parameter input | Keys / units |
| --- | --- |
| tune1, tune2, tune3 | gain (frequency ratio) |
| level1, level2, level3 | gain (linear amplitude ratio) |
| filter | cutoff (Hz), q |
| contour | depth (Hz) |
| filter_env, amp_env | attack, decay, release (seconds); sustain (ratio) |
| master | gain (ratio) |

The independent client should convert semitones/cents to positive
frequency ratios and constrain musical gain ranges. The underlying
generic module domains are not the instrument's eventual UI ranges.
Waveforms are setup-only, not writable scalar parameters. The Model D
baseline gaps (ladder, noise, waveform/range control, glide, modulation,
tracking, external input, etc.) are tracked in the roadmap.

## Software smoke and focused regression

From the checkout root after configuring and building:

```sh
ctest --test-dir build-release --output-on-failure --no-tests=error \
    -R '^(subtractive_instrument|grafited_subtractive_smoke)$'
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
checked at specified sample indices. Steady-state sine tests compare
SVF gain with its theoretical bilinear-transform magnitude at 440 Hz
and 3520 Hz, and a Q=4 resonance at cutoff. The stress fixture aligns
three sine sources to demonstrate bounded output at conservative
master gain and overload at a deliberately excessive gain. These
are finite, deterministic operating points, not a proof over all
parameter trajectories or evidence of hardware safety.

## Independent controller (E4b.1 candidate)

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
| osc1.level, osc2.level, osc3.level | percent, 0..100 |
| filter.cutoff | Hz, 20..18000 |
| filter.q | Q, 0.1..4 |
| filter.contour | Hz, 0..12000 |
| filter_env.*, amp_env.* | attack/decay/release 0..10 s; sustain 0..100 percent |
| master.gain | linear ratio, 0..0.2 |

These are initial application limits, not DSP limits or a clipping
guarantee. Start native playback at low volume. Waveform and the
unimplemented Model D features are not exposed.

Example shell commands (one command per line):

```text
controls
state
tune 2 0 7
set filter.cutoff 900
set osc3.level 25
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
The Python API also accepts absolute-frame scheduling.

Stream registration is lazy; a single stream preserves producer order.
No automatic retry, reconnect or stream renewal after expiry (the
negotiated idle timeout currently is 120 s). A lost registration
response also prevents further registration in that controller.
A rejected receipt is not
success; indeterminate/uncertain submissions stop further mutation.
Close abandons unresolved/faulted streams locally and does not shut
down the service or release notes. Explicit note-off and sustain-off
are the caller's responsibility. CC123 respects sustain; CC120 kills
shared notes and envelopes but is not scoped Panic, cancellation, or
a reset of all DSP history. Mute is host-wide. Avoid these shared
operations unless appropriate; no per-client note ownership is implied.
A null-backend test is not a native playback test.

Unit checks: `ctest --test-dir build-release --output-on-failure --no-tests=error -R '^subtractive_controller$'`.
Real-daemon raw signal verification is E4b.2, not established by these
controller unit tests.
