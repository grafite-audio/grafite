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
blocks. The default patch is intentionally quiet. Native listening,
full tuning/response characterization and the independent instrument
controller are separate gates; no hard real-time claim.
