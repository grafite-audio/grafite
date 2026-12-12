# Development roadmap

This document is prospective. See [STATUS](STATUS.md) for current
acceptance, [architecture](ARCHITECTURE.md) for implemented contracts,
[decisions](decisions/README.md) for rationale, and
[review disposition](reviews/2026-12-08-REVIEW-4-ASSESSMENT.md)
for the fourth review. Sequence is planning guidance, not a release
commitment or a frozen numbering scheme.

## Next functional milestones

The shared-ingress, emergency control, applied-state publication and
local host/discovery cycle is implemented and locally accepted. See
[STATUS](STATUS.md) for the closing CI gate and historical evidence.
Resume with session/contract stabilization only after the checkpoint
is explicitly closed. Group coherent verifiable milestones; split
only when independent risky contracts require distinct validation.

### Session and module contract stabilization

- Schema 2 candidate flattens id/label and uses structured connections
  with a reserved colon separator (not an expression DSL), while
  retaining typed options and strict parsing. S4 implements an explicit
  converter for unreleased schema-1 files; validate migration and then
  measure the session-layer packaging/compilation prototype.
- Specify compatible major.minor module and voice contracts, exact
  version semantics, allowed additive changes and preset compatibility.
  Same-major newer minor may satisfy older requirements only if
  defaults, units, ports and semantics remain compatible; reject older
  provider minor or incompatible major. Distinguish provider release,
  module/voice contract, ABI, session schema and control protocol.
- Name/version the existing voice interface first, including units,
  reset, completion and lifecycle semantics. Future MPE/percussion/
  sampler interfaces may require additional allocation/control policies;
  no universal arbitrary voice engine upfront.
- Test deterministic read/write/migrate, old/new compatibility,
  malformed inputs, port/parameter semantics, presets and external
  consumers. Reassess schema version before any release.
- S5a candidate extracts only JSON codecs and migration into a static
  session component with private JSON implementation. Measure clean and
  incremental builds, binary sizes and external consumer cost against
  S4. Accept, revise or revert based on evidence; keep DSP core header-only.
  SessionBuilder extraction is a separate decision. No stable ABI implied.

### Control contract and independent Client SDK (E3)

- Preserve the distinct host mute, explicitly supported module Panic,
  reset and MIDI-only cancellation semantics. No inferred generic
  reset/CC120 support or atomic cross-resource transaction. Add richer
  operation identity, admission policy and applied/committed semantics
  deliberately, not as an incidental extension of existing endpoints.
- Browser discovery needs a safe bootstrap, not broad token-free API
  access. Keep explicit local-token compatibility and no credentials
  in portable sessions, host configuration or repository.

- Formalize transport-neutral commands/resources/results/errors and
  version/capability negotiation, queued vs applied vs committed,
  command identity/retry policy, expected revision where needed,
  resource/clock generation and bounded published state.
- Describe HTTP adapter with formal schema (evaluate OpenAPI) and
  bounded JSON bodies, pagination and explicit limits where needed;
  retain v1 compatibility or version changes deliberately. Avoid
  unbounded expansion of the ad-hoc parser. Evaluate SSE for
  notifications, WebSocket only as justified; snapshots fan out on
  control side, never direct processing memory.
- Reusable language-neutral contract, C++ and Python clients first,
  optional JS/TS later. No mandatory DSP core dependency. Demonstrate
  two independent clients controlling two connected graphs in a
  precomposed session; deterministic actual signal transfer.
  No requirement to make standalone synth a daemon client.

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
