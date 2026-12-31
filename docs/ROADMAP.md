# Development roadmap

This document is prospective. See [STATUS](STATUS.md) for current
acceptance, [architecture](ARCHITECTURE.md) for implemented contracts,
[decisions](decisions/README.md) for rationale, and
[review disposition](reviews/2026-12-08-REVIEW-4-ASSESSMENT.md)
for the fourth review. Sequence is planning guidance, not a release
commitment or a frozen numbering scheme.

## Corda integration

The [optional session provider](GRAFITED_SESSION.md#optional-corda-instrument)
is available in grafited. Next verify native MIDI, stereo routing and
latency on hardware. Browser control belongs in the Corda client using
the existing v2 API. Keep the subtractive application independent.

## Next functional milestones

The shared-ingress, emergency control, applied-state publication and
local host/discovery cycle is implemented and locally accepted. See
[STATUS](STATUS.md) for the closing CI gate and historical evidence.
Session/contract stabilization S0–S6 is accepted and integrated into
develop and main. The closeout push CI is accepted (see STATUS). Group coherent
verifiable milestones; split only when independent risky contracts
require distinct validation. Current schema, compatibility, voice and
package contracts are in the architecture references and acceptance
evidence in STATUS. Reassess schema version before any release; future
MPE/percussion/sampler interfaces and any further SessionBuilder
extraction require independent justification. No stable ABI implied.

### Control contract and independent Client SDK (E3)

The E3a direction is recorded in [ADR 0006](decisions/0006-extension-boundaries.md).
The following increments are ordered gates, not release commitments.

| Phase | Deliverable and acceptance gate |
| --- | --- |
| E3a | Source inventory and architectural decisions; no runtime changes |
| E3b | Transport-independent service extraction; direct domain tests and unchanged v1 regression suite |
| E3c | Generation-scoped identity, capabilities, typed admission, explicit scheduling and bounded retry ledger; deterministic tests for stale, duplicate, lost and expired commands |
| E3d.1 | Consolidate internal LocalHttp transport; opt-in bounded JSON bodies, strict framing, absolute deadlines and negative tests; no mandatory external library |
| E3d.2a | Versioned capabilities, bounded JSON command admission and stream lifecycle on the native listener; v1 regression |
| E3d.2b | Generation-bound paginated discovery and state reads, bounded serialization, OpenAPI contract and exercised message-schema conformance |
| E3d.3 | Retire generic daemon HTTP v1; migrate CLI, lifecycle/diagnostics and behavioral tests to v2; preserve standalone synth API |
| E3e.1 | Independent standard-library Python source SDK; typed commands/receipts, explicit stream retry and real-daemon tests |
| E3e.2 | Independent compiled C++ client, private native POSIX transport, typed control and parity tests |
| E3e.3 | Packaging and independent installed/source consumers; complete client parity and CLI integration, no DSP/session build or link requirement |
| E3f | Two independent clients controlling a precomposed connected session; numerical proof of signal transfer and downstream control |
| E3g | Review, complete software gate, packaging, documentation and authorized consolidation |

Use STATUS for actual E3 acceptance and the next gate. Preserve mute,
scoped Panic/cancellation and single-producer ownership. Polling first;
SSE only after a bounded fan-out design. Browser bootstrap, dynamic
topology, remote authorization, plugin ABI and native hardware acceptance
remain separate work. Independent SDKs do not require changing the
standalone synth. E4 is the approved next application milestone;
other ecosystem candidates are not a committed order.

### First playable orchestrated instrument (E4)

Target: at least the musical functionality of a Minimoog Model D,
without promising circuit-level or perceptual equivalence. Retain
general-purpose DSP modules, a precomposed daemon session and an
independent application using the public SDK. The original Model D
signal path is the minimum functional reference; modern reissue
features and digital conveniences can extend it where justified.
Reference: [Model D operation manual](https://manuals.plus/m/80b8f7949681fadf61587a9a9b79967fa46c3c2a926e513288009cb6d8d33bfb).

| Phase | Deliverable and acceptance gate |
| --- | --- |
| E4a.1 | Three oscillators, independent tune/level, mono mixer, SVF, two ADSRs, contour depth, VCA and master gain; load shipped JSON, offline signal and block-invariance regression, daemon smoke |
| E4a.2 | Characterize pitch ratios, parameter isolation, filter/envelope response, note priority and output headroom; deterministic numerical tests |
| E4b.1 | Independent SDK controller, parameter discovery, bounded controls, virtual MIDI, requested/applied distinction, explicit failure policy and unit regression |
| E4b.2 | Real-daemon controller integration and numerical raw signal regression |
| E4b.3 | Stabilization of real-daemon tests and HTTP/control-clock diagnostics; resolve observed failures before advancing functionality |
| E4c.1 | Native audio preparation: explicit mono-to-stereo boundary mapping, compatible controller discovery, software regression without MIDI hardware |
| E4c.2 | CoreAudio playback via service-owned virtual MIDI, listening and note lifecycle with conservative volume |
| E4c.3 | Physical MIDI acceptance, sustain, bend, controls, documented hardware configuration and measured timing where possible |
| E4d.1a | Generic discrete parameter contract, metadata, ingress, persistence, SDK and compatibility checks |
| E4d.1b.1 | Generic dynamic oscillator module and stable waveform codes; phase continuity, transitions, spectral and real-time tests; real discrete parameter admission |
| E4d.1b.2 | Expose three waveform controls in the subtractive instrument, independent controller and persisted targets; native listening deferred to consolidated E4d gate |
| E4d.1c | Oscillator ranges, master/fine tuning and independent instrument controller |
| E4d.1d.1 | Runtime glide and note priority, compatible default gate behavior, numerical and real-daemon tests |
| E4d.1d.2 | Explicit musical envelope retrigger and legato articulation, independent from emergency kill; native listening in consolidated E4d gate |
| E4d.2a | Generic deterministic white/pink noise source; seed/reset, discrete color, spectral and real-time regressions |
| E4d.2b | Audio source enable/level and noise integration; preserve default patch and characterize headroom |
| E4d.2c | Independent oscillator 3 frequency and low range; phase continuity |
| E4d.2d | Linear modulation mix, CC1 wheel, musical pitch modulation of oscillators 1 and 2; acyclic routing |
| E4d.2e | Opt-in logarithmic cutoff modulation with compatible additive SVF contour |
| E4d.2f | Continuous keyboard tracking and combined numerical, performance and integration review |
| E4d.3a | Generic four-pole linear TPT/ZDF ladder, analytic response, sample-accurate controls, bounded allocation-free processing and reference timings |
| E4d.3b | Nonlinear ladder drive, bounded feedback solve, resonance/self-oscillation, harmonic and aliasing characterization |
| E4d.3b quality | Fixed-factor 2x/4x oversampled nonlinear ladder, explicit FIR latency and CV alignment, measured alias/cost and reset/partition/RT gates |
| E4d.3c.1 | Integrate 4x ladder into shipped instrument, musical resonance and drive mapping, receiver/preset contract, signal and daemon regression |
| E4d.3c.2–3 | Shared release selection, contour and articulation, offline preset migration, headroom and combined regression (one gate) |
| E4d.4a | Logical external input, normalized clamp, independent level/enable, default-patch preservation, silent native playback, numerical and client regressions |
| E4d.4b.1 | Explicit opt-in CoreAudio capture binding and lifetime, FIFO/drift bridge and diagnostics; device-free validation |
| E4d.4b.2 | Continuous ALSA capture contract, stop/join and error semantics, reuse of native capture bridge and device-free validation |
| E4d.4c.1 | Generic typed explicit delayed domain routes; fixed frame delay independent of actual block partition, bounded prepared storage, instantaneous DAG preserved; numerical and allocation regressions |
| E4d.4c.2 | Optional declarative session links, strict delay and resource validation, existing session compatibility and round-trip regressions |
| E4d.4d.1 | Bounded default-off post-VCA/pre-master internal feedback via explicit delayed route, control/preset compatibility, exact delay, reset, kill, partition and allocation regressions |
| E4d.4d.2 | Combined feedback operating-point characterization, active independent controller/daemon regression and software review; native verification separately |
| E4d native gate | Consolidated physical audio/MIDI listening for E4d features after software gates; maintainer explicitly deferred hardware checks; preserve separate evidence |
| E4e.1 | Independent local browser prototype using the public SDK/controller; all 55 musical controls, discovery, requested/applied observations, virtual/computer keyboard, bounded serialized control, failure and lifecycle handling |
| E4e.2 | Versioned application patches, sequential generation-checked live recall and applied capture, isolated diagnostic factory patches, bounded audition gain and integrated application acceptance |
| E4e.3 | Original musical workspace, organized controls and diagnostics, persistent desktop performance controls, scalable native widgets and usability review |
| E4f | Functional coverage review, numerical/RT gates, full CI, native acceptance, documentation; main promotion only with authorization |

**Checkpoint (2026-12-26).** E4d.1a through E4d.1d.2 are software
accepted at `1eb136f`; the maintainer confirmed the local gates and
CI 50614051364 passed all eight jobs. The preliminary architecture
review and E4d.2 split are agreed. E4d.2a is software accepted;
All E4d.2 increments and the timing consolidation are software
accepted at `686b5c4` (maintainer-confirmed local checks and CI
50648218181, 8/8). E4d.3a and the independent multi-client
clock observation correction are software accepted at `e39a403`
(local checks and five repeated runs, CI 50653471728, 8/8).
E4d.3b native-rate reference is software accepted at `ffafdc7`
(local checks and CI 50655210589, 8/8). The oversampled ladder
quality follow-up is accepted at `ed92477` (focused local Release
and CI 50657459515, 8/8); 4x chosen for the shipped instrument.
E4d.3c.1 is software accepted at `872e04f` (all local checks and
CI 50659737156, 8/8). E4d.3c.2–3 is software accepted at
`1a15a36` (reported local gate and complete CI). E4d.4 is split
into logical input, CoreAudio and ALSA capture, delayed routing and
feedback. E4d.4a is software accepted at `7b88231` (local and CI
50845133053, 8/8). E4d.4b.1 is software accepted at `87eda57`
under the documented runner-availability policy (local gate and all
six Linux CI jobs; macOS jobs not executed). E4d.4b.2 is software
accepted at `64e0599` (maintainer local gate, ten focused Release
tests and CI 50903286031, 8/8). E4d.4c.1 is software accepted
at `072bd91` (maintainer local gate, 12 focused Release tests and
CI 50906865047, 8/8). E4d.4c.2 is software accepted at `02a43db`
under the documented runner-availability policy (local acceptance,
ten focused Release passes and all six Linux CI jobs; macOS jobs not
executed). The clock-observation follow-up at `18e2771` is software
accepted (maintainer full local gate and repeated Release checks; CI
51936684329, 8/8). E4d.4d.1 is software accepted at `2d47e21`
(maintainer full gate, 12 focused Release passes and CI 51948652171,
8/8). E4d.4d.2 closes the feedback software characterization and E4d
software review, accepted at `90728ab` (maintainer confirms all
checks, 12 focused Release passes and CI 51951217281, 8/8).
The consolidated E4d native gate remains open; see [STATUS](STATUS.md)
for acceptance evidence and handoff. No main promotion is implied.

Model D baseline coverage includes three oscillators with range,
waveform and tuning controls, a five-source mixer (oscillators,
noise and external signal), a separate controlled delayed feedback
return, 24 dB/octave resonant ladder filter with
keyboard tracking, filter and loudness contours, glide, pitch and
modulation wheels, oscillator 3 as modulation source and source
switches. Software equivalents of pedal/CV controls are sufficient;
physical analog connectors are outside software parity. A separate
LFO, independent ADSR releases, velocity, configurable priority,
MIDI/CC mapping and presets are useful extensions, not substitutes
for baseline features. Live preset recall remains separate from the
prepared preset and session contracts. External input and controlled
feedback have explicit software contracts; native acceptance remains
separate. E4a–c are playable interim prototypes, not Model D
feature-complete acceptance. GUI work can overlap sound shaping
after the control contract is clear. No mandatory GUI dependency
in core or daemon, no new protocol without demonstrated need.

After E4d.4d.2 software acceptance, start E4e design/prototyping with
the null backend even if the consolidated hardware gate is still
deferred. This does not accept E4d native behavior or finish E4.
The first prototype should reuse the independent instrument controller
and its 55 control descriptors: one serialized SDK owner off the UI
thread, bounded/coalesced unsubmitted scalar updates, ordered MIDI
note edges, requested/applied observations, generation/discovery
and explicit failure handling. Do not imply that closing a client
releases notes or stops the service. The maintainer selected an independent local browser application
(Python standard-library loopback adapter; no new daemon protocol).
The first E4e.1 prototype covers the control and keyboard paths.
E4e.2 provides application-specific complete patches, factory
diagnostics and a bounded audition gain range. The panel performs
sequential scalar recall with generation checks and partial admission
reporting, not an atomic batch or implicit new daemon endpoint.
Applied capture is one complete parameter page; canonical offline
preset preparation and save/reload remain unchanged. After the
E4e.2 software gate, use isolated diagnostic listening to validate
the application. E4e.3 refines presentation and ergonomics without
changing the controller/daemon contracts. The maintainer approved
a compact single-screen design with rotary controls, graphic mixer
faders, three parameter previews and a hideable four-octave keyboard.
The implementation is a review candidate, not native acceptance.
Complete deferred native input/feedback checks and keep physical
validation and final E4f review as separate evidence
gates; polyphonic expansion of this monophonic instrument is a
separate design decision, not a substitute for E4 acceptance.

### Optional polyphonic subtractive instrument extension

Agreed 2026-12-28, following the review of an external application
experiment based on `26447b8`. Begin functional implementation only
once the official E4e.3 local software gate and practical review are
accepted. This is an independent extension, not a new prerequisite for
E4f. Retain the shipped monophonic session, its 55 controls and preset
semantics, and keep the deferred E4d native gate explicit.

| Increment | Planned deliverable and acceptance gate |
| --- | --- |
| Polyphonic instrument | Reuse the generic declarative `grafite.voice.midi1` 1.0 pool, allocator, parameter replay and reserve/stealing semantics; stable, collision-free public parameter addressing with old valid sessions preserved; independent oscillators, noise, ladder and contours per voice, shared patch and post-mix master. Start with eight nominal voices, characterize 2/4/8/16, static mix/headroom, voice lifecycle and reset, pitch bend, sustain, deterministic block partition, finite stress and allocation-free processing, real-daemon save/reload and CI inventory. |
| Application and native review | Reuse the approved compact panel and SDK; explicit mono/poly capabilities and preset semantics, optional independently managed daemon launch/reconfiguration with safe mute and failure/recovery behavior, native MIDI/audio/voice stealing checks and usability review. No runtime graph mutation or changes to independent-client ownership by implication. The application candidate implements these software capabilities; see STATUS for acceptance. Next: consolidated physical MIDI/audio, voice stealing/headroom, native timing and usability verification, then E4f. |

Do not import the experimental conditional key-renaming patch, unscaled
voice summation, fivefold master default increase or process restart
policy without tests and a reviewed contract. Decide stable parameter
names before persisting new polyphonic recipes; preserve legacy valid
public keys. Measure the existing fixed `capacity`, `root_capacity`
and `unity` mixes before selecting a default; retain conservative startup
level and distinguish numerical bounds from acoustic safety. A new voice
resets its prepared child; verify oscillator phase/noise seed policy and
completion/output silence rather than promising identical mono timbre.
External input, feedback and monophonic articulation remain mono-only
in the initial polyphonic instrument; any cross-voice or shared external
routing is a separate architecture decision. No arbitrary graph cycles,
new mandatory dependencies, dynamic graph rebuild in processing or
implicit E4f acceptance.

### Application consolidation and ecosystem

- Preserve programmatic standalone synth as a C++ API example.
  Consider an additional standalone declarative reference built from
  the same session as an orchestrated application; avoid claiming
  identical behavior of distinct recipes. Shared topology only where
  the applications genuinely promise the same instrument semantics.
- Reusable effects rack for guitar/voice, mixer, measurement and
  analysis tools; more DSP modules with numerical tests, smoothing
  policies (log/exponential), configurable control and headroom.
- Optional native plugin SDK/host: external-build trusted prototype,
  compare CLAP/LV2 and benchmark before freezing versioned narrow
  C ABI; C++ wrappers, metadata validation and code lifetime pinning.
  Separate provider/catalog addition from graph insertion. Startup
  loading initially, no live unload or untrusted native code.
  Verify ABI failures, duplicate IDs, candidate rollback, allocation,
  numerical equivalence, teardown on Linux/macOS, Windows separately.
- Dynamic orchestration: resource identity/generation, ownership,
  permissions, explicit sharing, quotas, disconnect behavior and
  revision-checked stopped transactions over complete candidates.
  Then bounded live handover, event-generation/state policy,
  delayed reclamation and transition/latency tests. Do not equate
  registration with active graph mutation.

## Explicit parallel tracks and deferred engineering

- Native audio duplex: final ALSA MIDI and continuous daemon hardware
  acceptance, direct PCM, configurable device/period/buffer/lead and
  measured latency, independent clocks and RT priority. Keep validated
  defaults; reproduce measurements at controlled settings, no latency
  inference from FIFO occupancy. Optional RawMIDI/JACK/other backends
  and Windows native backend (WASAPI/ASIO), PipeWire and network audio as
  separate justified milestones, not committed dependencies.
- Generalized multichannel hardware and simultaneous sources/sinks
  (hardware, files, memory, analysis and later network). Explicit
  per-stream FIFO, prefill, under/overflow/discontinuity, EOF/drain,
  errors, off-thread read-ahead and recording finalization. Bounded
  recording/history buffers have distinct ownership from transport
  FIFO. Stream large files, add file SRC/format extensions/seek
  (float PCM, RF64/FLAC as justified). Independent hardware clocks
  require explicit bridges, timing translation/resampling and latency
  accounting. Media transport play/pause/seek/loop/tempo distinct
  from monotonic DSP position; pause cannot rewind device/DSP clock.
- Multicore DSP: retain serial reference, future bounded runtime-owned
  executor for independent domain graphs, voice groups then coarse
  branches, deterministic reductions, explicit worker/dependency/
  buffer lifetime policy, benchmark tails/deadlines/XRUNs and speedup
  vs coordination overhead. SIMD separate; see
  [ADR 0004](decisions/0004-serial-reference.md).
- Transport, in-memory looper, sampler and multitrack recorder;
  DAW/editor and nondestructive projects are possible clients, not
  immediate core requirements.
- Optional offline Python/NumPy bindings for composition/configuration/
  control, not sample-level RT Python; additional transports/backends
  only where justified.
- Continuous engineering: expand ASan/UBSan, TSan, optional RTSan
  and fuzz harnesses, numerical/allocation regression coverage,
  render-batch forwarding helpers, benchmark ingress/setup, refine
  diagnostic publication, preserve Release-mode checks and portable
  CMake consumer tests. No unmeasured hard-RT claims.

## Deferred local host and native device work

- Explicit CoreAudio output-device UID and hardware buffer selection,
  extended audio-device discovery and hotplug remain native backend work.
  Current default output and ALSA PCM configuration remain supported.
- Validate physical MIDI UID stability, simultaneous native/service
  ingress, negotiated ALSA parameters and independent hardware clocks.
  Windows discovery/configuration requires its own path, locking,
  permission and device policy validation.

## Distribution and manuals

Maintain unified development while interfaces change. Extract
independent consumers only when dependency and compatibility
contracts justify it; retain optional native backends with core.
Package versioned public headers/targets and later optional compiled
components deliberately. No mandatory GUI, frozen plugin ABI,
automatic repository split, or release/tag before authorization.

Comprehensive versioned documentation is a deliverable before stable
release: user and embedding guides, C++ API/ownership/errors/RT,
DSP equations/units/numerical validation, custom module/application
guide, tool manuals, protocol/schema/version/security/migration,
diagnostics/benchmarks/hardware procedures and limitations. Prefer
tested examples and navigable/exportable references. Choose generator
and publication pipeline after interface stabilization.
