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
standalone synth. Reassess the next functional milestone after E3g;
the following ecosystem candidates are not a committed order.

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
