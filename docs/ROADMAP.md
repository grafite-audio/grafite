# Development roadmap

This document is prospective. See [STATUS](STATUS.md) for current
acceptance, [architecture](ARCHITECTURE.md) for implemented contracts,
[decisions](decisions/README.md) for rationale, and
[review disposition](reviews/2026-12-08-REVIEW-4-ASSESSMENT.md)
for the fourth review. Sequence is planning guidance, not a release
commitment or a frozen numbering scheme.

## Next functional milestones

Close the shared-ingress software gate and documentation consolidation
before changing functionality. Group coherent verifiable milestones;
split only when independent risky contracts require distinct validation.

### Host emergency control and applied state (E2c3)

- E2c3a: generic host-wide output mute with bounded ramp, latched
  silence and explicit unmute. Contract and acceptance recorded in
  [services](architecture/services-and-applications.md) and STATUS.
- E2c3b: explicit module Panic and MIDI-only ingress cancellation;
  scoped operation and acknowledgement contracts in the service reference.
- E2c3c: generic applied scalar target publication at a bounded
  sample-domain cadence; verify local/CI acceptance before E2c4.
- Keep module/graph Panic, reset and host mute semantically separate.
  Advertise supported operations explicitly. No generic inference from
  CC120, noexcept or RT reset; reject unsupported operations.
- Define cancellation boundaries for independently published source
  prefixes and later arrivals. Do not assume one atomic multi-source
  transaction or automatically reset arbitrary DSP state on mute.
- Publish coherent generic applied scalar targets with bounded
  ownership/snapshot semantics, distinct from queued/requested/effective
  values. No live mutable DSP reads. Test unsupported graphs, all
  buses, full queues, concurrency, actual output and acknowledgement.

### Local host configuration, credentials and discovery (E2c4)

- Shared service infrastructure, not synth-specific. Generate
  cryptographically secure per-instance credentials; protected
  owner-only local runtime descriptor, atomic publication/cleanup,
  explicit instance identity, stale/crash handling, safe file creation
  and verification (no symlink/permission race assumptions), no secrets
  in sessions or repository. Keep explicit GRAFITED_TOKEN override
  for controlled tests. Never print secrets as routine diagnostics.
- CLI/client discovery avoids copying token or port for an unambiguous
  local instance; choose explicitly if multiple instances. Retain
  authenticated loopback HTTP; browser discovery needs a separate safe
  bootstrap mechanism, not broad token-free API access.
- Separate machine-local grafite.host policy (tentative schema/name):
  backend, audio devices/buffers, MIDI queue source bindings, protection
  and listening policy; no credentials. Resolve persistent native
  identity where available, exact unambiguous name fallback, explicit
  index last; reject ambiguity. No hotplug guarantee. Define CLI
  override precedence and cross-platform path/permission policy.
- Validate permissions, lifecycle, multi-instance and concurrent
  startup, stale descriptors, auth failures, legacy override and
  independent daemon/synth use on supported platforms. Windows path
  and security contract explicitly planned, not a current guarantee.

### Session and module contract stabilization

- Review compact canonical JSON before first stable schema: flatten
  id/label and use structured connections with unambiguous reserved
  endpoint separator (not an expression DSL). Preserve typed options,
  strict parsing, explicit schema/migration; choose compatibility
  converter for unreleased prototype files deliberately.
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
- Measure session layer compile time, incremental/clean build,
  binary size and packaging cost. If justified, extract a compiled
  static session component with private JSON implementation; keep DSP
  core header-only. No stable shared-library ABI implied.

### Control contract and independent Client SDK (E3)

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
