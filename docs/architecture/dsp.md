# DSP and synthesis contracts

[Architecture overview](../ARCHITECTURE.md) · [Development](../DEVELOPMENT.md) · [Roadmap](../ROADMAP.md)

This reference describes the current implementation and its contract. Validation
records and earlier contracts belong to [history](../history/2026-12-08-pre-consolidation/MANIFEST.md)
and [STATUS](../STATUS.md). Future work belongs to the roadmap.

## Sampled controls and reusable primitives

Mono sampled audio buffers also represent control signals: frequency
in Hz, binary gate, amplitude ratio, and other explicitly documented
units. The graph author connects compatible meanings; no extra CV port
kind or automatic unit conversion. GainNode uses multichannel audio
and one scalar event input (linear ratio [0,4], configurable default);
opt-in smoothing follows [control contracts](events-and-control.md).
No implicit clipping or normalization by the core.

## Oscillator

OscillatorNode preserves its original sine default and mono frequency
input. An immutable setup waveform selects sine, triangle, rising saw
or 50% square. Its grafite.oscillator@1.0 port and option contract is
unchanged. Render before advancing phase. Use local polynomial
band-edge corrections (PolyBLEP for step discontinuities, integrated
PolyBLEP/PolyBLAMP for slope discontinuities) at the instantaneous
normalized frequency. Corrections approximate bandlimiting, especially
under rapid modulation; no claim of alias-free output. Zero frequency
freezes phase and evaluates the uncorrected shape; nonfinite,
negative or above-Nyquist frequencies silence and freeze phase.
Output channels are identical. Reset sets phase zero.

DynamicOscillatorNode (grafite.dynamic_oscillator@1.0) shares the
same sample kernel and audio ports (frequency, audio) and adds a
parameters event input. Setup waveform (default sine) selects the
initial/default target, channels selects output width, and
transition_seconds (default 0.005, finite 0..1) sets the fade duration.
The parameter waveform has local ID 1, unitless discrete choices:

| Code | Key | Definition |
| ---: | --- | --- |
| 0 | sine | Sinusoid |
| 1 | triangle | Existing corrected triangle |
| 2 | saw | Existing corrected rising saw |
| 3 | square | Existing corrected 50% square |
| 4 | reverse_saw | Negative rising saw |
| 5 | wide_pulse | Corrected 25% positive duty |
| 6 | narrow_pulse | Corrected 12.5% positive duty |
| 7 | triangle_saw | Equal linear mixture of triangle and rising saw |

Pulse BLEP corrections act at phase zero and the falling edge.
Bipolar pulses retain DC mean 2*duty-1 at coherent stationary
frequencies (no implicit DC blocker or amplitude normalization).
The triangle/saw mixture is a defined generic shape, not a circuit
model. No arbitrary pulse-width modulation, oversampling or sync.

All valid events precede the addressed sample; nonmembers are ignored.
The authoritative parameter target changes immediately. Ordinary
updates ramp the shape weights from the current mix to a one-hot
target over N=ceil(transition_seconds * sample_rate) samples;
the update sample advances one step and the Nth reaches the target.
Zero duration switches directly. Every evaluated shape uses the same
phase/frequency; phase advances once per valid frequency sample.
Retarget from the current weights, not the original source or a
held sample; repeated targets do not restart. Equal-offset ordinary
updates coalesce to the last target, initialization acts immediately
in event order. Reset restores the configured target and phase zero;
initialization restores the target immediately without resetting phase.
Invalid frequency still advances control time; it does not advance
oscillator phase. The transition uses fixed-size arrays, no allocation,
and evaluates at most eight shapes per sample (one when settled).
This limits transition-induced steps but cannot guarantee absence
of all audible artifacts under arbitrary modulation or switching.

## Signal clamp

grafite.signal_clamp@1.0 (SignalClampNode) has matching N-channel
audio input and output and channels (default 1) as its sole option.
The normalized sample contract is explicit: pass finite samples in
[-1, 1] unchanged, saturate finite samples outside that interval at
the respective endpoint, and replace NaN and infinity with zero.
Stateless, allocation-free and RT-resettable; no dynamic limiting,
gain control, implicit normalization or physical safety guarantee.
Use intentionally at a selected input/return boundary, not as an
implicit graph, host or device policy.

## Signal enable

grafite.signal_enable@1.0 (SignalEnableNode) has matching N-channel
audio input/output and one parameters event input. Options: channels
(default 1), enabled (exact code 0 off, 1 on; default 1), and
transition_seconds (0..1, default 0.005). Parameter enabled (ID 1)
uses the same two choices. A shared linear 0..1 gain ramps from
the current value on a target change; last valid equal-offset target
wins, repeated targets do not restart, initialization snaps. Reset
restores the configured state. At zero gain output is exactly zero
(including for nonfinite input); otherwise multiply by the shared
gain without clipping or sanitization. The module does not alter
upstream processing, phase, stored level or graph structure. No
allocation or lock during processing or reset.

## Noise source

grafite.noise@1.0 (NoiseNode) has no audio inputs, mono signal output,
and one parameters event input. Setup options: color (white default
or pink), seed (integer 0..4294967295, default 1), transition_seconds
(0..1, default 0.005). Parameter color (ID 1) has exact codes 0 white
and 1 pink. The node is free-running; amplitude and enable belong to
separate graph operators.

PCG XSH-RR 64/32 uses unsigned 64-bit state, multiplier
6364136223846793005 and increment 1442695040888963407. Reset initializes
state to seed + increment and discards one draw; then initializes 15
pink rows from successive draws. A draw maps the high 24 output bits
to a signed integer in [-8388608,8388607]. Each sample consumes two
draws (white and row replacement). A 15-bit counter increments modulo
32768; on nonzero counts replace the row indexed by trailing zeros,
on zero replace none. Pink is the sum of all 15 held rows and fresh
white divided by 2^27; white is divided by 2^23. The integer running
sum cannot overflow. Both outputs are bounded by unity, but pink
has lower RMS (nominally about 0.144 versus 0.577 for white); no
automatic RMS equalization, clipping or DC removal. Pink approximates
1/f power over a finite normalized frequency range, not all frequencies.

Both sequences advance regardless of color; changing color never
reseeds. Use a linear sample-domain crossfade via ParameterSmoother,
ordinary equal-offset updates coalesced, initialization immediate;
reset restores seed, configured color and transition state. Zero
frames advance neither generator. Separate instances own independent
state (identical configuration/seed yields identical sequences).
Steady sequences depend on sample index, not sample rate or block
partition; sample rate changes physical spectral limits and transition
length. Cross-platform floating-point bit equality is not guaranteed.
Processing and reset use fixed state and bounded work, no allocation,
locks, entropy, or I/O.

## Linear crossfade and pitch modulation

grafite.crossfade@1.0 (CrossfadeNode) blends two mono sampled inputs
a and b in the same unit: lerp(a,b,mix). Output signal is mono.
The parameters event input exposes mix (ID 1, ratio 0..1, default 0).
Setup options mix and smoothing_seconds (0..60, default 0.02) define
the reset target and linear ramp. Initialization snaps, same-offset
ordinary updates coalesce, unchanged targets do not restart. A
nonfinite operand is replaced by zero independently of the other.
The blend is linear, not equal-power, and does not normalize or clip.
No allocation or phase/state change in upstream sources.

grafite.pitch_modulation@1.0 (PitchModulationNode) is a stateless
mono operator: frequency in Hz, semitones CV, frequency out in Hz.
The result is frequency * exp2(clamp(CV,-24,24)/12). Invalid or
negative frequency produces zero; nonfinite CV is neutral. Zero CV
or zero frequency takes an exact passthrough path (no exp2).
Unrepresentable results are zero. No parameter bus, implicit
smoothing, phase state or Nyquist clamp. Oscillators still own
their frequency validity policy. Work is bounded per sample; actual
deadline margin under modulation must be measured, not inferred
from allocation tests. Both modules support real-time reset.

## Frequency source

grafite.frequency_source@1.0 (FrequencySourceNode) routes a mono
frequency in Hz. It has mono frequency input/output and one parameters
event input. Parameters (also setup defaults) are mode (ID 1: 0 follow,
1 fixed; default 0), frequency (ID 2: 0.1..20000 Hz; default 440),
and range (ID 3: 0 normal, 1 low; default 0). Immutable low_ratio
(default 1/64, finite in (0,1]) sets the low register. Smoothing_seconds
(default 0.02, 0..60) controls three independent linear ramps, applied
at sample offsets; initialization snaps each specified parameter,
equal-offset updates coalesce, unchanged targets do not restart.

The output is lerp(input, fixed_frequency, mode_weight) multiplied
by lerp(1, low_ratio, range_weight). All three ramps advance even if
their contribution is currently inaudible. Negative/nonfinite input
is treated as zero; the fixed path is independent of it. Follow mode
in the normal register is neutral for valid nonnegative input. No
Nyquist clamp, oscillator reset or MIDI policy; downstream nodes
own tuning and oscillator validity. Prepare/reset restore the configured
targets. Processing and reset use fixed state and no allocation.

## Pitch scale

The generic grafite.pitch_scale@1.0 (PitchScaleNode) takes one mono
frequency input and returns one mono frequency output (both Hz).
Its parameters port exposes range (discrete ID 1, codes 0..5 with
keys down_3, down_2, down_1, unison, up_1, up_2) and cents (continuous
ID 2, -100..100 cent). Setup range defaults to 3, cents to 0 and
smoothing_seconds to 0.02. The combined ratio is

    r = exp2(range - 3 + cents / 1200)

The existing ParameterSmoother ramps the linear ratio, not cents,
with sample-accurate target changes. Valid ordinary updates at the
same sample coalesce; initialization restores immediately in event
order. Reset restores both configured targets. Repeated targets do
not restart the ramp. No per-sample exponential in steady state,
no allocations in processing, no oscillator phase or note state.
Negative/nonfinite frequency or nonrepresentable output returns zero;
no Nyquist clamp (the oscillator enforces its own frequency policy).

## Combined envelope

EnvelopeNode is an N-channel ADSR-controlled amplifier with separate
mono gate and amplitude inputs. Static times in seconds are rounded to
samples, sustain is a ratio. Rising/falling gate attacks/releases from
current level; nonzero N-sample stage reaches target on sample N and
zero-duration stages collapse on entry. Legato positive gate does not
retrigger; amplitude changes are immediate and invalid amplitude is zero.

## Frequency tracking

grafite.frequency_tracking@1.0 (FrequencyTrackingNode) converts
mono frequency (Hz) into mono octaves relative to an immutable
reference_hz (0.1..20000 Hz; default 440). The parameters input
exposes depth (ID 1, ratio 0..1, default 0); smoothing_seconds
(0..60, default 0.02) sets the sample-domain depth ramp.

For valid positive frequency, output is depth * clamp(log2(f/reference),
-16,16). Zero depth returns exact zero without a logarithm. Invalid,
zero or negative input is neutral; depth time still advances.
Cache the logarithmic deviation while input is unchanged.
Initialization snaps, ordinary equal-offset events coalesce and
unchanged targets do not restart. Reset restores the configured depth
and invalidates the cache. No allocation, MIDI interpretation,
sampled frequency smoothing or implicit conversion in the graph.

## State variable filter

StateVariableFilterNode uses two trapezoidal integrator states per
audio channel with shared coefficients. Setup selects lowpass,
highpass, bandpass or notch; no mode switching. Audio port 0 is the
multichannel signal; mono ports 1 and 2 add cutoff (Hz) and Q to
the scalar parameters on event input 0. Unconnected CV ports resolve
to silence. Parameter IDs cutoff=1 and q=2, with base range 5..20000 Hz
and 0.1..10. Effective cutoff clamped to min(20000, 0.45*sample_rate)
and Q clamped to the base range. Nonfinite modulation treated as zero;
nonfinite input resets only the affected channel and yields zero.
Apply events before each sample; update coefficients only on a change
without resetting integrator state. Optional base cutoff/Q smoothing;
no allocation, clipping, CV smoothing, nonlinear saturation or gain compensation. Bandpass is unnormalized
(gain Q at cutoff); other modes may also exhibit resonant amplification.
A finite output guard handles pathological values, not a limiter.
Extreme time-varying controls are not certified stable for all inputs.

grafite.svf@1.0 retains three audio inputs, one audio output and one
parameters input. grafite.modulated_svf@1.0 uses the same class,
state, setup options, parameter IDs and kernel, adding the fourth
audio input cutoff_octaves (mono). The Hz sum is the smoothed base
cutoff plus finite additive Hz CV. For positive sum, multiply by
exp2(clamp(octave CV,-16,16)); ignore nonfinite octave CV. If the
sum is nonpositive it reaches the lower cutoff bound without an
exponential. Clamp once after modulation to [5,min(20000,0.45*rate)].
Q remains additive and clamped. A zero octave CV skips exp2 and
preserves the original sample path, including the additive contour.
No kernel duplication, reset or clipping on modulation changes.
The opt-in port contract is a distinct type, not a compatible minor
version; old sessions remain loadable. An application changing receiver
type must explicitly migrate any affected preset entries; the generic
validator remains strict. Timing depends on changing coefficients
(tan) and exp2; informational offline benchmarks are not real-time
deadline proofs.

## Linear four-pole ladder

grafite.linear_ladder@1.0 (LinearLadderNode) implements four
trapezoidal one-pole low-pass stages in cascade, with negative
feedback from stage four to the first input. This is a linear
TPT/ZDF reference, not a transistor-level or nonlinear emulation.
For the topology and context see the [Faust VA effects reference](https://faustlibraries.grame.fr/libs/vaeffects/)
and [Dynamical Systems for Audio Synthesis: Embracing Nonlinearities and Delay-Free Loops](https://www.mdpi.com/2076-3417/6/5/134).
The implementation follows the following algebraic derivation,
not external source code.

For effective cutoff f, let g=tan(pi*f/rate), G=g/(1+g),
B=1-G. With four integrator states s0..s3, each stage has
y=G*u+B*s and update s'=2*y-s. From the cascade,

    y4 = G^4*u + B*(G^3*s0 + G^2*s1 + G*s2 + s3)
    u  = x - k*y4
    u  = (x - k*B*(G^3*s0 + G^2*s1 + G*s2 + s3))/(1+k*G^4)

Compute u before updating any stage, then advance all four
states once. There is no one-sample delay in the feedback loop.
Coefficient changes preserve state; cache G/B/G^4 by cutoff and
update the inverse denominator when cutoff or feedback changes.
At fixed coefficients, prewarped frequency response is

    H(frequency) = 1 / ((1 + j*r)^4 + k)
    r = tan(pi*frequency/rate) / tan(pi*f/rate)

DC gain is 1/(1+k), magnitude at f is 1/(4-k). The four-pole
analog prototype has asymptotic 24 dB/octave roll-off; digital
warping alters the slope near Nyquist. At k=0 the gain at f is
0.25 (-12.04 dB), so f is the individual pole frequency, not
the overall -3 dB point. Resonance k is the dimensionless raw
feedback coefficient, not SVF Q or a percentage. Stationary
stability follows from the analog poles of (1+s)^4+k and
the bilinear transform: their maximum real part is
-1+k^(1/4)/sqrt(2), negative for 0<=k<4. Restrict k to [0,3.8]
to keep a nonzero stability margin. This argument does not prove
stability for arbitrary time-varying coefficients.

Contract: channels (positive, default 1), cutoff (Hz, default
1000, 5..20000), resonance (ratio, default 0, 0..3.8),
smoothing_seconds (0..60, default 0). Audio ports in typed
order: N-channel audio input; mono cutoff_cv (Hz), resonance_cv
(additive ratio), cutoff_octaves (octaves); N-channel audio output.
Event input parameters exposes cutoff (ID 1) and resonance (ID 2).
CVs are sample-domain signals; unconnected graph inputs are zero.
The effective cutoff uses the same law as modulated_svf:
smoothed base plus additive Hz, multiplied by exp2(clamped octave
CV) for a positive sum, then clamped to [5,min(20000,0.45*rate)].
Octave CV clamps to +/-16, nonfinite CV is neutral. Resonance
uses smoothed base plus additive CV clamped to [0,3.8].
Initialization snaps, ordinary updates coalesce, unchanged targets
do not restart smoothing. Invalid events are ignored.
Prepare requires finite rate >=20 Hz. Construction allocates
four double states per channel; processing/reset do not allocate.
Nonfinite audio resets only its channel and emits zero, as do
nonfinite state/output or output beyond Sample representation.
Suppress state tails below 1e-30. These guards are not a limiter.
No saturation, drive, self-oscillation, automatic gain compensation,
oversampling or filter bypass. The nonlinear model is a
separate contract, validated against this small-signal reference;
do not use linear feedback at or above 4.

## Nonlinear four-pole ladder

grafite.nonlinear_ladder@1.0 (NonlinearLadderNode) uses the same
linear TPT stage topology with one nonlinear junction inside the
instantaneous feedback loop. It is an abstract musical filter,
not a transistor model or four separately saturated integrators.

Let d be external input drive, k the raw feedback coefficient,
m=B*(G^3*s0 + G^2*s1 + G*s2 + s3), and a=k*G^4. Define

    S(z) = z/sqrt(1+z*z)
    u = S(d*x - k*y4)
    y4 = G^4*u + m
    p = d*x - k*m
    F(u) = u - S(p-a*u)

The rational saturation is odd, smooth, asymptotically bounded
by +/-1 and has slope 1 at zero. Drive affects the input only:
it is not a multiplier on k and does not change the small-signal
oscillation threshold. For finite p and a>=0, F is monotonic:
F(-1)<=0, F(1)>=0 and F'(u)=1+a/(1+(p-a*u)^2)^(3/2)>=1.
The unique solution is bracketed in [-1,1]. Start with
S(p/(1+a)); use at most eight safeguarded Newton evaluations,
falling back to the bracket midpoint if a step leaves the
bracket. Stop at absolute residual <=1e-12; otherwise use at
most forty bisection evaluations and return the final midpoint
if needed (absolute root error <=2e-12 by bracket width).
a=0 takes the direct saturator path. Advance all four stage
states exactly once, after the solve, never during iteration.
No stale output approximation or open-ended convergence loop.
The input range comes from finite Sample values (binary32),
drive <=8 and bounded states; the squared arguments fit double.

For small signals below the oscillation threshold, the model
approaches d/( (1+j*r)^4 + k ) with r as in the linear ladder.
At k>4 the zero solution is linearly unstable but remains exactly
zero without excitation. A nonzero impulse can seed a sustained
oscillation; the saturation controls amplitude. Frequency,
amplitude and distortion depend on cutoff, feedback, signal
level and sample rate. No injected noise or deterministic seed.
Do not equate feedback k with SVF Q.

Uniform bound under arbitrary allowed sample-domain CV: for
one stage, s'=(1-2G)*s+2G*u. For G<=1/2 this is a convex
combination of s and u; for G>1/2, an invariant state bound
M*U holds for |u|<=U if M>=G/(1-G). Since cutoff/rate<=0.45,
M=tan(0.45*pi)>1 is sufficient. The output y=G*u+B*s
is also bounded by M*U. Apply the argument recursively to
four stages starting at reset, using |u|<=1. Thus M^4 is
a conservative bound on output, not a normalized headroom
or quality guarantee. Nonfinite audio clears its channel;
state/output guards and tail suppression match the linear
module. No clipping, limiting or implicit normalization.

Contract: same port order and cutoff/Hz/octave semantics as
linear_ladder; separate module type and independent metadata.
Parameters cutoff=1 (Hz 5..20000 default 1000), resonance=2
(ratio 0..6 default 0), drive=3 (ratio 0.25..8 default 1).
Additive resonance CV clamped after smoothing. Drive has no
sampled CV input in this contract. The three scalar controls
share the configured smoothing_seconds (0..60, default 0);
initialization, ordinary event coalescing and reset follow
ParameterSmoother. Positive channels, finite sample rate
>=20 Hz. Per-channel four double states allocated at setup.
No allocation or blocking during process/reset, and no
mandatory third-party dependency.

No oversampling in this baseline. The nonlinearity can produce
harmonics above Nyquist which fold into the audible band. Measure
folded spectral components and performance before deciding
oversampling quality and latency; higher-native-rate comparisons
are diagnostics, not equivalent to a resampled 48 kHz render.
Any optional oversampling must have an explicit rate-conversion,
latency and state/reset contract. Do not silently substitute this
module into the shipped SVF instrument or migrate Q presets.

## Fixed-factor oversampled nonlinear ladder

grafite.oversampled_ladder@1.0 (OversampledLadderNode) is a
separate latency-bearing type, not a modification of the
native-rate nonlinear_ladder@1.0 contract. It has the same
parameters, CV ports, defaults and ranges, plus setup-only
integer factor (2 or 4, default 2). The internal rate is
factor*host_rate, while the effective cutoff remains capped
by the host rate [5,min(20000,0.45*host_rate)]. The scalar
solver and four stage update operations are shared verbatim
with the native-rate channel kernel. The input saturation is
evaluated at each internal sample, not on the host signal
before interpolation.

For factor L, the internal symmetric FIR has 64*L+1 taps
with center 32*L, cutoff 0.44/L cycles/internal sample, a
Blackman window, zero endpoints and normalization to unit
DC gain. Interpolation scales the coefficients by L and
evaluates the L polyphase branches from one host-rate history.
Decimation filters the high-rate ladder output, evaluating
the symmetric dot product at phase zero (absolute internal
frame n*L for host frame n). Both filters use bounded mirrored
ring storage and fixed coefficient arrays, with no sample
movement, allocation or per-sample design. The two FIRs each
have 32 host frames of group delay; total added FIR group
delay 64 host frames (1.333 ms at 48 kHz), independent of L.
The ladder itself has frequency-dependent phase; 64 is not
a promise that all output features are pure delayed copies.
The FIRs are causal, with pre/post ringing relative to their
center delay. No graph-wide automatic delay compensation,
new host clock, additional audio graph rates or live factor
switch. Applications comparing or summing parallel paths
must explicitly account for the difference.

Event handling, scalar smoothing, CV validity, additive Hz and
octave law and resonance clamping run once per host frame.
Store the effective cutoff, resonance and drive in a 32-frame
control delay, initially filled with the clamped configured
values. Use the delayed tuple for all L substeps (sample and
hold); no CV oversampling filter or interpolation. This
aligns control updates with the nominal input FIR center,
not the entire spread of its impulse response. Initialization
snaps the host smoother, but the effective internal tuple
still follows the same delay. Parameter targets and ingress
timestamps refer to the host timeline; they are not delayed
readbacks. Zero-frame processing advances no state. Per-channel
audio invalidity clears FIR and ladder state and emits zero
for that frame, without resetting another channel or shared
control history. Reset restores configured targets, clears both
FIRs and ladder states and fills the control delay again.
No allocation or blocking during process/reset.

For L>=2 and host cutoff <=0.45*host_rate, the internal
cutoff/rate <=0.225, hence G<1/2. With the bounded input
junction and initial state zero, each ladder state update
is a convex combination and its magnitude is bounded by
1 (up to roundoff). The decimation FIR may overshoot; its
absolute tap sum bounds finite output and is less than 3
for both factors. This is not a limiter or normalized
headroom guarantee. Finite input interpolation uses double
arithmetic and may exceed the binary32 range internally;
the saturator's double argument remains safe.

The pair's transition starts near 0.4*host_rate; do not
infer a flat response to Nyquist. For the measured 48 kHz
case, the pair is approximately flat at 18 kHz and attenuates
towards 24 kHz. A higher internal rate reduces folding but
does not eliminate all aliases; sample-held modulation,
input spectra and saturation generate additional artifacts.
Acceptance includes actual resampled host-rate alias tests,
not just a higher native-rate comparison, and benchmarks
reported per host sample. See STATUS for measured evidence.

## Modular control operators

AdsrState provides the same sample-domain stage machine to AdsrNode
and the existing EnvelopeNode wrapper. AdsrNode emits mono [0,1]
from mono gate; no velocity or audio processing. VcaNode accepts an
N-channel signal and mono gain [0,4]; zero/invalid gain silences
output, positive gain multiplies samples without smoothing or clipping.
ControlMathNode emits bias + scale * (a + b or a * b) for mono inputs;
unconnected ports are zero. Nonfinite/nonrepresentable results are
zero. No implicit unit conversion or modulation mixing.

LfoNode emits bipolar sine, free-running from phase zero on reset;
rate is ParameterBank rate=1 in [0,100] Hz, effective Nyquist limit,
sample-offset changes preserve phase. Render then advance. Depth,
offset, summation and multiplication are separate graph operators.
All allocations occur in setup; no new port kind or core scheduler
changes. Control-math scale/bias remain setup configuration; AdsrNode
stage parameters are described below.

## MIDI monophonic controller

The fixed ordered set implements last eligible held-note priority for
one selected MIDI channel (zero-based API). Repeated note-on refreshes
priority/velocity, not a second occurrence. Note-on velocity zero and
Note Off release; retain pitch and velocity after final release.
Legato overlap keeps gate high. At each sample process equal-offset
events in stream order before outputs.

Use an ordered set of eligible notes (pressed
or retained by sustain), with separate fixed pressed flags. Last
eligible note wins; pedal-up removes unpressed notes and restores
priority among pressed notes. CC123 releases physical keys respecting
pedal; CC120 clears all notes and emits a one-sample kill pulse.
CC121 restores supported controllers (bend center, wheel zero, pedal
up), leaving pressed notes intact. Bend LSB/MSB assembled to 14 bits,
center 8192; map each half to [-1,1] including endpoints and multiply
pitch by 2^(range*bend/12). Default range two semitones, setup 0..24.
Bend affects release tails; no smoothing or RPN support.

First three mono outputs retain indices 0 frequency (now bent),
1 gate, 2 velocity; append 3 CC1 [0,1], 4 bend [-1,1], 5 pedal
0/1, 6 kill 0/1. Apply events in order before emitting samples.
AdsrNode adds optional zero-default kill input 1: reset envelope
before processing gate at that sample. CC120 with no new note
silences immediately via the example VCA; a later same-sample note
attacks from zero. This does not reset oscillator/filter history
or all other graph state. Existing EnvelopeNode unchanged. Clients
must route kill to ADSR for reset semantics.

The native examples can use LFO * CC1 before the vibrato ratio
transform, or fixed modulation depth; see the native guide.

### Runtime glide and priority

The legacy grafite.midi_note_controller@1.0 keeps its single MIDI
event input, seven sampled outputs and fixed last-note policy.
grafite.articulated_midi_note_controller@1.0 enables the same
MidiNoteController implementation with a separate parameters event
input at index 1. Its three controls are:

| ID | Key | Domain | Default |
| ---: | --- | --- | --- |
| 1 | glide | seconds, 0..5 | 0 |
| 2 | priority | 0 last, 1 low, 2 high | 0 |
| 3 | glide_mode | 0 legato, 1 always | 0 |

Parameter events precede MIDI events at equal offsets; coalesce
ordinary parameter updates before choosing the eligible note.
Low/high select the minimum/maximum of the same held/sustained set;
last uses the existing ordered set. Non-selected key presses do not
alter the selected pitch or velocity. No second note tracker.
Priority changes reselect immediately, and use the same glide rule
as a note change. Invalid values do not change targets.

Glide is a constant-duration linear-Hz trajectory (not exponential
or constant-rate cents). A transition starts from the current
unbent pitch, takes ceil(glide * sample_rate) samples and reaches
the new target on the Nth sample; zero time snaps. Retargeting starts
a new ramp from the current value; repeated pitch targets do not
restart. Duration and mode changes apply to future transitions,
not an active ramp. In legato mode a detached attack snaps to its
note; always mode glides even on detached attacks once a previous
note has sounded. First attack after reset or CC120 snaps; CC120
cancels the ramp, preserving parameters. Normal final release
retains the selected pitch and lets an active ramp finish during
the tail. Bend multiplies the gliding frequency independently
and remains immediate. Initialization events restore targets
immediately; explicit reset restores the configured controls and
440 Hz idle state. No allocation, no gate pulse or envelope retrigger
introduced by these parameters. CC120 kill behavior is unchanged.

### Musical retrigger (independent of kill)

grafite.retrigger_midi_note_controller@1.0 uses the same
MidiNoteController implementation and ports as the articulated
variant, plus audio output index 7 (retrigger, mono 0/1) and the
discrete parameter retrigger (local ID 4, default 0).

| Code | Key | Rule while gate stays high |
| ---: | --- | --- |
| 0 | legato | Never emit a musical pulse |
| 1 | note_on | Final selected eligible note received a positive Note On at this sample |
| 2 | selection | Note-on rule, or final selected note differs from the previous sample |

A duplicate selected Note On qualifies in modes 1 and 2. A
non-selected Note On alone does not. Mode 2 includes fallback on
release/pedal-up and runtime priority changes. Parameter updates
precede MIDI; multiple events at an offset coalesce to the final
selection. Only one pulse is possible at each sample. No pulse
when the gate rises from zero or ends low, or when CC120 occurs
at that sample; ordinary gate edges and kill already cover these
cases. Velocity and glide semantics are unchanged. The bounded
note-on bitset is transient and no processing allocation is needed.
Reset restores the configured policy; CC120 preserves it.

grafite.retrigger_adsr@1.0 uses the same AdsrNode/AdsrState as
grafite.adsr@1.0, with a third mono sampled input (index 2).
A positive finite retrigger sample while gate is high restarts
attack from current level using current attack time; consecutive
positive samples restart on each sample, not only on a rising edge.
With gate low it is ignored. Process parameter events first, then
kill, then gate/retrigger; kill clears the state before any new
attack and therefore a same-sample new note starts from zero.
Decay/release rules and completion output are unchanged. Zero
attack/decay still collapse immediately per the existing rules;
no unconditional click-free claim. This is musical rearticulation,
not a reset of oscillator, filter or other DSP history.

The existing three-parameter articulated MIDI contract and
two-input ADSR contract stay available unchanged. The new modules
are generic; the subtractive graph explicitly fans the retrigger
signal to both its amplitude and filter envelope.

### Shared sample-domain release policy

grafite.switchable_adsr@1.0 retains the four ADSR scalar
parameters and both outputs of grafite.retrigger_adsr@1.0,
adding mono release_mode at input index 3. Exact sample codes:
0 independent (configured release), 1 off (fixed 5 ms),
2 decay (own configured decay). Unconnected zero, fractional,
negative, nonfinite or other values select independent. The
short release uses the same rounded sample-count convention as
the other stages; it may round to zero at very low rates.
Policy and duration latch at gate fall, after same-frame parameter
updates; changes in a release do not alter its ramp. A new
attack starts from current level, and kill resets the state
before gate/retrigger without changing parameters. No new
processing allocation; previous ADSR types are unchanged.

grafite.release_mode@1.0 exposes one event parameter mode
(id 1, exact choices independent/off/decay, default independent)
and emits its value as a mono sampled signal each frame. It
provides sample-accurate fan-out to multiple envelopes without
multiple independent events or a shared mutable object. The
source has no smoothing; its reset restores the configured code.
The subtractive example explicitly connects the shared policy to
both envelopes. The amplitude contour remains downstream of
the ladder on the host timeline, so release/kill does not clear
the ladder's internal state.

## Polyphonic allocation and voice lifecycle

VoiceAllocator owns only musical policy, one selected MIDI 1.0 channel.
Capacity 1..128, fixed after construction. Idle slots by lowest index,
then oldest allocated releasing, then oldest allocated active slot.
Allocation age is an ordered slot array, not a wrapping counter.
Duplicate Note Ons are independent occurrences; Note Off consumes FIFO
by pitch, including a bounded per-note debt for stolen pressed notes.
At most 65535 outstanding occurrences per pitch; excess Note Ons are
ignored. MIDI 1.0 has no occurrence identity; this is a chosen policy.
CC123 clears outstanding key history respecting sustain; CC120 clears
all assignments/history immediately but retains controllers. CC121
centers bend, clears wheel and releases unpressed sustained notes.
A stale physical release after CC120/123 cannot be distinguished from
a new occurrence by MIDI 1.0. No automatic lost-message recovery.

PolyphonicVoiceNode implements the voice interface grafite.voice.midi1
1.0 for declarative sessions; the C++ VoiceGraphPorts factory has the
same contract. It is an ordinary DSP node, owning independent
CompiledGraphs built by a factory in prepare(). The pool owns six mono
sampled inputs (frequency Hz, gate, velocity, wheel, normalized bend,
sustain), N-channel audio output and mono completion output per voice.
Frequency includes pitch bend (do not apply it twice); gate is 1 for
active and 0 for releasing, velocity is note-on velocity / 127, wheel
is CC1 / 127, bend is normalized [-1, 1], sustain is 0 or 1. The
controls are held over each rendered event-delimited segment. No event
outputs belong to this voice interface.
Unused controls may be left unconnected; both outputs must be connected.
Additional explicitly declared parameter input buses are described below. Child graphs must
explicitly guarantee that after completion their output remains silent
and completion positive until reset, and support arbitrary subblocks.
Completion is meaningful only during releasing; it is synchronous and
belongs to the current assignment, not a delayed callback. ADSR adds
output 1, positive when idle including the final release sample.
A zero sustain level is not completion while gate is active.
Graph authors with downstream effects/tails must supply their own
completion criterion, rather than blindly expose ADSR completion.

An opt-in Node::supports_realtime_reset() defaults false, queried
after prepare off the audio thread. CompiledGraph requires all nodes
to opt in; CompositeNode delegates recursively to its prepared child.
Existing reset semantics are otherwise unchanged. The audited synth
nodes opt in. Each new voice assignment resets its entire prepared
graph, including parameter defaults; shared patch values are restored as
specified below. No generic reset guarantee is
inferred from noexcept. No prepare or reconstruction during process.
Idle graphs do not run. CC120 resets the pool and silences immediately.
An instrument can use nested CompositeNodes when their children opt in.

Process ordered events at their exact offsets, in stream order, then
render the segment up to the next event with the parent's absolute
timeline. All same-offset events precede audio. Supply current controls
to active and releasing graphs. After each segment retire releasing
slots that report completion; no cross-graph feedback edge or extra
block delay. A completion inside a segment is observed by the next
allocation boundary, and the voice must remain silent meanwhile.
Mix slots in ascending index order using smoothed master gain and the
static mix divisor. No active-count normalization or limiter. Optional
steal transitions and overlap reserve are described below. MPE is not
implemented. Dense events may increase subblock processing work.

## Shared polyphonic parameters

PolyphonicVoiceNode exposes a separate parameter event input (index 1,
MIDI remains index 0). ParameterBank owns the authoritative patch,
including master_gain (ID 1). VoiceParameterBus declares child event
inputs and VoiceParameterRoute maps instrument IDs to receiver-local IDs.
Schema is explicit before prepare; all direct receivers must have the
target ID, compatible unit/range and identical default. Each bus has
unique local IDs and sufficient event capacity for complete replay.
A bus may fan out to compatible receivers. No graph lookup on the
processing path; prepared event buffer views are cached.

Merge boundaries of both ordered streams, MIDI first then parameter
updates at equal offsets, before rendering the corresponding sample.
The last valid parameter update wins. Unknown/invalid/out-of-range
values do not change the bank. Dirty slots receive the current snapshot
as zero-offset child events once before their next nonempty segment.
Assignment replay uses initialization events; active/releasing updates
use ordinary events and preserve ramps.
Active and releasing slots update immediately; idle slots remain dormant.
Assignment reset (including steal) marks the slot dirty; CC120 clears
sound/history but preserves patch; CC121/123 likewise do not reset patch.
Explicit node/Engine reset or successful reprepare restores defaults.
The same replay strategy applies even to a nested composite receiver
that correctly implements its published parameter interface.
No concurrent reads of live parameter values. No generic automation interpolation or arbitrary topology change;
opt-in smoothing and published instrument snapshots are described in the
control reference. Receiver parameters must be idempotent scalar settings,
not action triggers, because complete bus snapshots may be replayed.

Example stable public IDs: master gain 1, filter cutoff/Q 10/11,
vibrato/tremolo/wah rates 20/21/22 (only present for enabled components).
ADSR and modulation depth IDs are described below.
Waveform, filter mode and topology remain setup-only.
The optional external control bus on connect_polyphonic_voice is
explicitly exposed via Graph::expose_parameter and can use EventIngress.
CC mapping is optional and configured on the instrument (below).

## Dynamic envelope and modulation depth

AdsrNode exposes event parameters attack/decay/release in seconds and
sustain as a unitless level. Stage durations and decay target latch at
stage entry; an update does not restart or retime a ramp already running.
The current sustain setting applies immediately in sustain, or when
entering sustain after decay. This may introduce a level step. Equal
offset updates precede kill/gate handling and sample rendering. Kill
resets only envelope state; node reset resets the parameter bank too.
EnvelopeNode retains its static configuration and original behavior.
Time descriptors normally span 0..60 s, extended if an existing
constructor default exceeds 60 s; prepare validates representability
over the declared range. No smoothing.

ModulationDepthNode is an independent scalar-controlled mono transform:
bipolar d*x, ratio 1+d*x, attenuation 1-d+d*x, for clamped bipolar x.
Depth zero gives zero modulation (unity for ratio/attenuation).
Vibrato depth 0..1 ratio (default .02), tremolo depth 0..0.5 ratio
(default .4, output range .2..1), wah depth 0..20000 Hz
(default .8*initial cutoff). Wah depth is absolute Hz and does not
implicitly track later changes of cutoff. Existing example modulation
topology is retained; the affine transforms are replaced by this node.
LFO phase and filter state are not reset by parameter events.

Instrument IDs 30/31/32/33 map to ADSR attack/decay/sustain/release;
40/41/42 map to vibrato/tremolo/wah depth where enabled. Full example
schema now exposes 13 controls including master, cutoff/Q and LFO rates.
Shared patch replay is idempotent and does not retrigger envelopes.
Waveform and filter mode remain setup-only.

## Smoothing and static voice mix

The scalar smoother is described in the [control reference](events-and-control.md).
Voice assignment replay initializes each reset voice to current patch
values. Active/releasing replay uses ordinary parameter events and
retains ramps. Master gain advances once per sample even when idle;
a preallocated gain array preserves per-voice summation. VoiceMix capacity
(default), root_capacity and unity use fixed divisors independent of
occupied slots. No headroom/limiter guarantee. Native examples use
5 ms smoothing by default; their flags and comparison procedures are in
[development](../DEVELOPMENT.md).

## Bounded voice stealing transition

VoiceAllocator policy, note debt, sustain, and event ordering are unchanged.
The optional transition is configured in seconds at construction; zero
preserves the original immediate reassignment. Positive durations use
max(2, ceil(seconds * sample rate)) frames, with a 100 ms configuration
limit. Allocate two channel-sized sample arrays per slot during prepare.
No extra voice graphs, delayed events, allocations or locks in processing.

At reassignment, retain the last actually mixed pre-master voice sample
per channel and reset the child immediately. For N transition samples,
blend anchor and incoming voice using w = (N - 1 - k)/(N - 1),
k = 0..N-1. The first sample equals the anchor and the last equals the
incoming sample. The child processes from the original event offset.
The same master gain trajectory and static mix divisor scale both terms.
With no prior rendered history, no transition is started. Multiple steals
at one offset coalesce; stealing during a blend uses its most recent
mixed sample. A short residual drains toward zero if the child completes
release before the blend ends, without retaining its allocator assignment.
An idle slot reused during that residual restarts from the last sample.
CC120 and explicit reset clear all transition state immediately.
Reset clears the transition counter; CC120 does not.

This is a held-sample bridge, not an actual outgoing waveform crossfade.
It removes the per-slot sample-value discontinuity at reassignment when
master gain is continuous, not necessarily slope discontinuities or all
audible artifacts. It may add a short low-frequency component. Ordinary
attacks, ADSR, pitch, and parameter smoothing are unchanged. The new
child is initially masked by the blend, not delayed in processing.
Pending residuals are included in diagnostics.

## Waveform-preserving overlap reserve

VoiceOverlapSpec configures zero to 32 auxiliary graphs and a bounded
overlap duration in (0,100] ms (default 10 ms). The default reserve is
zero, preserving the previous behavior. A positive reserve requires a
positive sample-blend fallback duration. Logical capacity remains the
VoiceAllocator capacity; prepare builds capacity + reserve graphs.
The nominal mix divisor is unchanged. No extra MIDI assignments or
stolen-note debt are created by auxiliary tails.

On a rendered-slot reassignment, a free reserve graph is exchanged
with the outgoing graph by unique_ptr swap. No allocation, state copy
or graph compilation occurs on the processing path. The incoming child
resets and starts at the original MIDI offset using the current patch.
The outgoing child continues at the last rendered frequency, gate,
velocity, wheel, bend and sustain controls; its last applied patch
and any running internal smoothing are retained. The auxiliary fade is
external to the child ADSR: freeze the last gate (including release if
already releasing), and apply a bounded linear fade to zero. This
avoids an abrupt gate-induced discontinuity with a zero-release patch.
New live parameter/MIDI changes do not reach the detached graph; both
incoming and outgoing signals use the same current smoothed master gain.

For N = max(2, ceil(duration * sample rate)), use complementary weights
1-k/(N-1) and k/(N-1) over k=0..N-1. The new child renders immediately
but its contribution starts at zero. The old child advances its waveform
normally instead of holding a sample. If a fading-in graph is stolen,
its last applied attack weight scales its auxiliary tail. If no graph
is free, the existing last-sample blend takes over. A slot with an
ongoing last-sample blend or an idle residual likewise uses that blend
rather than inventing a waveform history. Same-offset reassignments
coalesce. Reserve slots become free at their fixed fade endpoint;
ordinary allocator release completion does not terminate an unrelated
auxiliary tail. The mixer renders at most nominal + reserve graphs,
and tails render no more samples than their remaining duration.

CC120 and reset clear every tail; CC120 preserves patch and counters,
reset restores defaults and clears counters. CC123 and sustain retain
their ordinary logical semantics. Diagnostics distinguish sample
blends, overlaps, overlap fallbacks, current/peak auxiliary tails and
pending transition state (counting logical transitions plus tails).
The sum of nominal and auxiliary amplitudes is not guaranteed below
unity; overlapping/repeated transitions may increase headroom needs.
No clipping or limiting is introduced. This is a true waveform
overlap, not the patch's unrestricted natural release.

## MIDI CC mapping

MidiCcMap is a setup-only lookup table of 128 optional absolute
7-bit CC bindings. A binding declares a stable parameter ID, range
in native units and linear or logarithmic interpolation. Validate
against the immutable descriptor schema; reject missing targets,
duplicate CCs, non-finite/out-of-range endpoints, reversed ranges
and nonpositive logarithmic endpoints. The endpoints are exact
at CC 0 and 127 (controller value, not controller number).
Reserve CC1/64 and channel-mode CC120..127, plus bank select,
Data Entry and RPN/NRPN selectors/increments; their semantics
are not replaced by mapping. No automatic mapping is installed
in generic instruments.

PolyphonicVoiceNode::bind_midi_cc() configures the map before prepare.
Matching channel CC messages are translated to ordinary ParameterEvents
at the same offset and applied through the existing parameter path.
At equal offsets MIDI is consumed first, then external parameter
events; the last valid target wins. CC121 retains the patch while
resetting the existing MIDI controls. CC120 retains targets/counters;
explicit reset restores defaults and resets the mapped-CC count.
Mapping affects live and releasing logical voices; detached overlap
tails retain their frozen child patch. Shared master gain remains live.
Mapping a knob logarithmically is independent of temporal smoothing.

## Guarantees and non-guarantees

| Guaranteed | Not guaranteed |
| --- | --- |
| Fixed independent voice slots and sample-offset events | Arbitrary MPE/per-source note ownership or lost-note recovery |
| Explicit voice completion and supported RT reset | Completion inferred from instantaneous zero audio |
| Bounded transitions and fixed mix divisors | Alias-free synthesis, click-free under all controls, or clipping headroom |
| Explicit units, ranges and parameter replay | Unrestricted generic automation or dynamic topology |
