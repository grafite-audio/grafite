# Independent review assessment — 2026-12-07

## Status and source scope

Maintainer and development assistant discussed and accepted the
consolidation direction on 2026-12-07. This is a working disposition
record, not a fresh independent security audit or an implementation
report. Source documents supplied privately by the maintainer:

| Source | Reviewed revision | Scope |
| --- | --- | --- |
| REVIEW.md | f758af2 | Tests, structure, CI, packaging |
| REVIEW-2.md | f758af2 | Timing, adapters, DSP, HTTP, performance |
| PROPOSTE.md | 70b5f93 | Technical evolution |
| ECOSISTEMA.md | 3351026 | Application ecosystem |

Current assessment baseline: develop 360b7dd, software 64c7986.
The original review documents are intentionally not reproduced in
the repository. Preserve them externally. Experimental sources cited
by the reviewer (clock_jitter, fuzz, alloc, subblock, oversize) were not
included in the supplied documents. Results are reviewer-reported,
not independently reproduced here. Static source spot-checks on
360b7dd confirmed several relevant code paths. CI for 64c7986,
3351026 and 360b7dd passed; native browser audio was confirmed by
the developer. No corrections below are claimed implemented.

The review supports the existing layered graph architecture, bounded
SPSC/event processing and generic voice graphs. Preserve this design;
positive sanitizer/fuzz/benchmark results have limited coverage and
do not establish real-time or production safety certification.

## Accepted consolidation work

Use the C1–C5 gates in ROADMAP.md; priorities are project decisions,
not a verbatim adoption of the reviewer plan. Dispositions below record the original review. C1a–b passed local
macOS and CI validation; optional RTSan remains unverified. C2 passed
local software, physical MIDI and CI validation. C3 passed corrected
local tests and CI. C4 passed local checks and all CI jobs. C5 passed
local tests and a read-only final audit; seven CI jobs passed; the cancelled
macOS Release job was resubmitted and final acceptance remains pending.
See STATUS and architecture sections 6.17–6.20 for current evidence.

| Item | Disposition | Scope / gate |
| --- | --- | --- |
| Release tests (R1 4.1) | Accept, C1 | Always-active checks; migrate side-effecting asserts; test actual Release library with NDEBUG |
| CI warnings, Release, sanitizers (R1 4.5; P V1–V3) | Accept/stage, C1 | ASan/UBSan, TSan, optional RTSan and fuzzing; feature-detect toolchains; no dependencies imposed on consumers |
| MIDI timestamp/order (R2 3.1) | Accept with design review, C2 | Preserve native timestamps, distinguish arrival ordering from native order; bounded correction diagnostics, coherent callback/subblock anchors, deterministic tests |
| Oversized blocks and invalid views (R2 3.3) | Accept, C3 | Validate public adapter sizes/channel counts/buses before access, define silence/error/counter and timeline behavior; internal preconditions remain explicit |
| Partial buffer clearing (R2 3.4) | Accept, C3 | Clear only frames meaningful under existing contract; test variable subblocks, do not remove clearing globally |
| Event order (R2 5.3) | Accept, C3 | Verify producer contract and diagnostic behavior; no unbounded sorting in RT |
| Nonfinite and out-of-range output (R2 4.4) | Accept with boundary separation, C3 | App/device protection, optional/default-on in daemon, counters; preserve generic offline DSP values; explicit limiter module separate |
| DSP regression (P V2) | Accept, C1/C3 | Objective spectral/time-domain measures, tolerance across platforms, controlled references and deterministic event rendering |
| HTTP responsiveness (R2 3.2) | Accept, C4 | Bounded fair nonblocking slots, deadlines, serialized control mutations; retain loopback and existing security checks |
| Main.cpp and examples dependency (R1 4.7, 5.4; R2 7.3) | Accept, C4 | Separate app hosting/options/control/transport; shared recipe code outside examples; preserve native example behavior |
| Repo hygiene (R1 4.2–4.3) | Accept with audit, C5 | Rename develop/ to tools/, update references, remove known scratch file, verified obsolete placeholders/duplicates; assess shims individually |
| Packaging (R1 4.4) | Accept, C5 | CMake 3.16 compatible top-level defaults, grafite::core, install/export/config and external consumer test; simplify repetitive test declarations |
| Working docs (R1 4.6) | Accept, C5 | Current STATUS, archived history, indexed architecture, accurate README; no loss of evidence or decisions |

Static checks confirmed: legacy assert tests and Debug-only CI,
strict MidiPacketInput submit path, per-block EventIngress clock
publication with renderer subblocks, assert-only adapter bounds,
full-output clear, append-only EventBufferView, one HTTP connection
slot, fixed daemon block/lead, absent install/export and app include
dependency on examples. The current daemon mixer already applies 1/N
normalization, correcting the review's characterization of its gain.

Do not globally change library assertion semantics or interpret
sanitizer success as a deadline guarantee. Do not replace native
CoreMIDI timestamps blindly with receipt time. The review's timing
simulation is not a hardware latency measurement. The current native
callback gate and drop diagnostics need evaluation in C2. Preserve
one logical producer per SPSC queue. Public adapter error policy must
be designed before implementation. HTTP panic is not an independent
hardware safety mechanism.

## Deferred but accepted directions

| Area | Disposition |
| --- | --- |
| Configurable block, event lead, backend buffering, physical round-trip latency | High value after timing consolidation; quantify rather than promise latency |
| ALSA RT priority, direct PCM, independent clocks, PipeWire | Native backend milestone; preserve ALSA and portable core; assess permission/fallback |
| Denormals | Plan optional platform-specific guard, test numeric/RT effects; no global FP changes without contract |
| ADSR sustain smoothing, exponential curves, octave modulation | Additive, configurable DSP evolution, preserve existing semantics by default unless a bug is established |
| Voice retrigger/steal policy | Configurable choices, no mandatory musical preference; validate allocator invariants |
| Aftertouch, MIDI2/UMP, MPE, running status, active sensing | Protocol-specific roadmap; do not silently discard future clock consumers |
| Buffer liveness, aligned storage, SIMD, CompositeNode aliasing | Profile first; preserve observable outputs and future parallel lifetimes |
| Multicore DSP (P G3) | Explicit milestone, not an optional indefinitely deferred optimization; retain serial baseline, domain graphs then voice groups then internal branches; architecture 6.15 |
| Graph export and diagnostics (P G2/U2) | Useful tools, plan after basic contracts |
| Session schema and presets (P U1) | 5.10.6 after consolidation; versioned schema, stable keys/IDs and migration; parser choice open |
| Live graph replacement (P G1) | Separate future contract for ownership, transitions and deferred reclamation; not prerequisite for initial persistence |
| CLAP, Python offline, OSC | Optional adapters with common semantics; CLAP/Python after packaging and suitable state contract |
| WASM, Raspberry Pi, WASAPI, additional transports | Evaluate by application need; no promise or mandatory core dependency |
| Release tags, package managers, public site | Later validated release/packaging milestone; no main merge/tag without explicit approval |
| Token timing, localhost, JSON formatting, batch events, multi-producer control | Evaluate in C4 or subsequent transport scope; maintain security and queue ownership; no mandatory new protocol |
| Documentation and manual suite | Explicit project deliverable before stable release; roadmap covers detailed technical and user manuals |

## Ecosystem disposition

Keep the general-purpose framework identity. Logical core, reusable
DSP modules and applications may be separate packages later; do not
extract repositories prematurely. Applications need not all be
hosted by grafited (standalone in-process use remains supported).

Prefer a general effects rack shared by guitar and voice over
committing to a guitar-only flagship. A small software mixer using
internal/file sources can precede professional multichannel live
mixing. Prioritize measurement and analysis as both independent
tools and validation of GRAFITE. Build DSP modules with numerical
regressions; expand transport, looper and async I/O before a bounded
multitrack recorder. Full DAW, dynamic graph editing and plugin host
are not immediate goals. Latency targets and reviewer time estimates
are indicative, not validated requirements or delivery commitments.

## Acceptance process

C1 first: inspect actual HEAD and test inventory, agree on the
implementation boundary, then apply code and tests in coherent
increments. Local Debug and Release, CI and relevant regression
must pass before advancing; document hardware tests separately.
Track closure in STATUS/ROADMAP, updating this assessment when
disposition changes. No further code or branch synchronization to
main is authorized by this assessment alone.
