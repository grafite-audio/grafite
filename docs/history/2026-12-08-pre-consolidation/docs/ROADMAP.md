# Development roadmap

Updated: 2026-12-07. This document orders work; architectural contracts
belong in [ARCHITECTURE.md](ARCHITECTURE.md). Evidence and the immediate
next step belong in [STATUS.md](STATUS.md).

## Completed baseline

1. Portable DSP core: nodes, typed ports, audio/event buffers, graph
   validation, topological compilation and execution.
2. External graph audio ports, Engine, AudioProcessor adaptation and
   offline WAV processing.
3. Experimental native CoreAudio output and capture, SPSC audio FIFO,
   planar rendering, resampling, drift compensation, channel routing and
   live Engine loopback. Diagnostics for callbacks and FIFO behavior.
   Validated on macOS hardware; not a claim of production-ready general
   audio-device support.

## Completed milestone 5.5: execution domains

1. Completed software and hardware validation of the single-graph
   ExecutionDomain as specified in
   [ARCHITECTURE.md, section 4](ARCHITECTURE.md#4-executiondomain-first-implementation-contract).
   Preserve Engine API and backend behavior; test direct contract and
   regression paths before progressing.
2. Completed fixed multi-graph ownership, typed domain-local identity,
   qualified port lookup and common timeline for independent graphs.
   See ARCHITECTURE.md section 5.1.
3. Completed declarative audio connections and local structural checks
   (5.5.3, ARCHITECTURE.md section 5.2) and deterministic topological
   order compilation and cycle rejection (5.5.4, section 5.3).
4. Completed software validation of installed same-block routing and
   fan-out (5.5.5, section 5.4); monograph hardware regression passed.
   Explicit fan-in mixing (5.5.6) passed software validation and
   monograph hardware regression. The connected multi-graph native
   loopback (5.5.7) passed software and native hardware runtime tests,
   including a 600-second run. The qualitative acoustic listening check
   passed on 2026-11-28 after adding configurable gain and output level
   diagnostics. See STATUS.md for scope and remaining limitations.

## Native ALSA on Linux (remaining hardware work deferred)

5.6.1. PCM discovery, optional CMake integration, RAII configuration
       and hardware-independent null PCM tests (validated on Linux Mint).
5.6.2. Native finite-buffer playback with controlled thread lifecycle
       and PCM transfers (validated on Linux Mint).
5.6.3. AudioProcessor playback integration (validated on Linux Mint).
5.6.4. Native capture and shared planar input sink (validated on Linux Mint).
5.6.5. Full-duplex Engine and ExecutionDomain integration (validated).
5.6.6. FIFO monitoring and drift adaptation (validated on default PCM
       in two 600-second multigraph runs; drift remains opt-in).
       Independent physical clock validation remains open.
5.6.7. Common backend contract review and validation (in progress).
       5.6.7a. Portable stream description (validated on Linux and macOS).
       5.6.7b. Public header layout and lifecycle review (validated;
               CI and Linux/macOS numerical loopback regressions passed).
       5.6.7c. Configurable audio endpoints and FIFO/PCM settings (in progress).
               c.1. Shared loopback CLI settings (macOS A/B passed;
                    Linux hardware validation pending).
               c.2. Correct native CoreAudio capture slice handling
                    (macOS A/B/C numerical regressions and CI passed).
       5.6.7d. Controlled buffer tuning and latency characterization
               (in progress on macOS; Linux hardware checks deferred).
               d.1. Initial sweep and file-based benchmark runner
                    (Python unit tests passed on macOS).
               d.2. Correct shutdown ordering and report counter deltas
                    (macOS and CI passed).
               d.3. Short FIFO sweep (720/960/1200 pass 3/3 each;
                    480 fails during streaming on tested Mac).
               d.4. Long-duration validation at target 960 (macOS,
                    one 600 s adaptive multigraph run passed; see STATUS.md).
               Linux default PCM short/600 s and mixed-rate regression
               passed (2026-12-05). Remaining: direct PCM, native buffer
               tuning, physical latency and independent clocks. Keep defaults.

Preserve the portable AudioProcessor contract and CoreAudio regression
coverage. Derive shared lifecycle/configuration interfaces from actual
implementations. JACK and other backends are optional later work.
Latency tuning and unrelated DSP features are outside 5.6.1.

## Completed portable-core milestone 5.7: hierarchical composition

Proceed while the remaining native hardware checks are deferred.
Milestone 5.6 remains open. See ARCHITECTURE.md section 5.8.

5.7.1. External graph event ports: declaration, typed connections,
       runtime binding and fixed-capacity event transfer, tests and
       documentation (validated on macOS and CI).
5.7.2. Nested CompositeNode: reusable graph construction, audio/event
       boundary mapping, lifecycle, deterministic same-block execution
       and integration tests (developer confirmed all local tests passed).

Group related changes into functional increments. Do not fragment
structural declarations, runtime bindings and their tests into separate
commits. Graph description/serialization and broader control APIs
remain subsequent work.

## Portable-core milestone 5.8: control plane and events

5.8.1. Qualified external event access, bounded absolute-frame SPSC
       queues, block ingress and optional audio adapter integration
       (locally validated on macOS, including native regression).
5.8.2. Parameter descriptors and sample-accurate parameter events,
       explicit addressing/exposure and DSP-side control semantics
       (locally validated on macOS).
5.8.3. Native MIDI ingress and host-clock to sample-timeline mapping.
       a. Portable processing-clock publication, nominal timestamp
          mapping and timed MIDI short-message adapter
          (validated on macOS and CI).
       b. CoreMIDI input, native timestamp conversion and macOS
          device validation (locally validated on macOS).
       c. ALSA Sequencer transport/monitor locally validated on Linux;
          native mono/poly synthesis implemented, receipt-time ordering
          correction verified in native runs. Intermittent external MIDI
          corruption and final acceptance remain open (2026-12-05).
          Optional RawMIDI alternative deferred.

Avoid direct cross-thread state mutation. Keep device-specific clocks
and control transport independent of the portable event data plane.
State publication and graph-level event routing are separate design
tasks when needed.

## Subsequent priorities (order indicative)

As of 2026-12-05, return to the macOS synthesis path while preserving
portable DSP and event contracts. ALSA Sequencer is implemented;
Linux PCM regression passed, but native MIDI hardware acceptance
remains open. Keep Linux as a regression platform. See STATUS.md. The first reusable monophonic MIDI-controlled voice and audible native
example are locally validated. Multiple waveforms are locally validated. A TPT state variable filter
with event and CV controls is locally validated. Modular ADSR, VCA,
LFO and control operators are locally validated. Advanced MIDI
controls are locally and acoustically validated. Next: fixed-allocation
polyphony and explicit voice lifecycle. Review composition and release
completion contracts before choosing the implementation; see STATUS.md.
Portable VoiceAllocator/PolyphonicVoiceNode and opt-in real-time
reset/completion contracts locally validated. Native polyphonic synthesis
example using shared example DSP wiring validated on macOS.
Native listening, final release and profiling validated on macOS;
offline saturation sweeps show headroom through 128 voices. Retain
serial execution. Shared polyphonic scalar parameter bank and explicit
child routing, dynamic envelope and modulation depth controls
locally validated together at 44017900 (C++ CI also successful).
Opt-in parameter and mono velocity smoothing validated (2026-12-06).
Bounded anti-click stealing validated (2026-12-06). Optional waveform
preserving overlap reserve validated (2026-12-06). Opt-in SPSC state
publication validated for polyphonic targets/voices/tails (2026-12-06).
MIDI CC mapping and application parameter input validated (2026-12-06).
The 5.9 synthesis/control foundation is sufficient to move to the
host/daemon vertical slice. See current checkpoint in STATUS.md.

## Current milestone 5.10: Runtime Host, grafited and first frontend

5.10.1. Portable RuntimeHost/RuntimeSession over ExecutionDomain,
        clock, ingress and qualified audio buses; shared native
        synth lifecycle and hardware-independent tests (validated,
        2026-12-06).
5.10.2. Minimal grafited executable with predefined instrument,
        foreground lifecycle, optional native MIDI, paced null driver
        and deterministic self-test; continuous ALSA playback
        (validated on macOS, 2026-12-06; native Linux pending).
5.10.3. Opt-in loopback HTTP/JSON v1, authenticated serialized control,
        schema/state queries, parameter and virtual MIDI submission,
        panic, shutdown and end-to-end test (validated, 2026-12-06).
5.10.4. First same-origin browser synth frontend (embedded HTML/CSS/JS,
        schema-driven controls, voice state, virtual keyboard and panic;
        CI and native sound check passed, browser checklist not fully
        recorded, 2026-12-06).
        b. Same-port listener restart, exclusive bind and complete
           stopped native MIDI diagnostics (validated on macOS and CI,
           2026-12-06).
5.10.5. Generalized graph/module registration and multigraph hosting,
        qualified routing and resource management.
        a. Fixed startup instrument registry, independent control/event
           resources, shared domain and stereo fan-in mixer; v1 qualified
           API routing and deterministic/integration tests
           (validated on macOS and CI, 2026-12-06).
        b. Instrument selection in the browser, resource-scoped input and
           pending-command lifecycle (software validated, 2026-12-07;
           native listening/MIDI deferred).
        c. Setup-time module registry, typed constructor configuration,
           native node factories and graph ownership transfer
           (software validated, 2026-12-07).
        d. Declarative graph construction, named bindings and typed links
           (software validated, 2026-12-07).
        e. Fixed multigraph/routing and runtime bus/queue configuration
           (generic C++ builders locally validated, 2026-12-07).
        f. Migrate existing grafited startup topology to generic builders
           and reusable app-local synth factory
           (CI and native browser audio validated, 2026-12-07).
           No live graph replacement or arbitrary recipe loading yet.
        Completed at the current software/functional acceptance scope;
        outstanding native hardware validation remains tracked.
5.10.6. Graph/session configuration and persistence (after 5.10.C;
        initial scope and sequencing to be agreed). Musical transport
        is a distinct later concern, not required for initial persistence.

## Completed milestone 5.10.C: technical consolidation

Agreed after independent review on 2026-12-07. This is a bounded
cross-cutting consolidation phase between completed 5.10.5 and 5.10.6,
not a reopening of validated milestones. See the [review assessment](reviews/2026-12-07-ASSESSMENT.md) for evidence, dispositions and scope.
Use the normal per-increment local acceptance gates.

- C1 — Test and validation infrastructure: always-active test checks
  (including Release), migrate existing tests, add Release CI and
  optional sanitizer/warning configurations. Establish sound regression
  and real-time instrumentation foundations; stage optional RTSan and
  fuzzing according to toolchain support.
- C2 — MIDI and processing clock correctness: reproduce mapped-frame
  regressions, preserve native timestamp meaning and ordered producer
  semantics, define a coherent callback/subblock timebase, add
  correction/drop diagnostics and deterministic regression tests.
- C3 — Audio robustness and efficiency: validate public adapter sizes
  and layouts in Release, define invalid-block behavior, clear only
  processed frames, verify event-order contracts, add application-level
  output protection and numerical DSP regression coverage.
- C4 — Application and control refactoring: separate grafited options,
  hosting, control semantics, JSON helpers and transport; move shared
  product recipes out of examples; bounded fair multi-slot loopback
  HTTP with serialized mutation and existing API v1 compatibility.
- C5 — Repository and packaging consolidation: rename develop/ to
  tools/ with all references updated, remove verified unused artifacts,
  install/export the core with a namespaced CMake target and external
  consumer test; reorganize working docs without losing history.

C1a–b passed local macOS and CI validation on 2026-12-07 (see STATUS).
C2 passed local software, physical MIDI and CI validation. C3 passed
local tests and corrected CI after the namespace fix. C4 passed local
checks and all CI configurations. C5 passed local verification and
static audit; all eight CI jobs passed on 2026-12-08, including the
resubmitted macOS Release job (run 47911163699).
Agree on each concrete scope and
acceptance criteria before editing. C1–C5 may be split only where
independent validation or a risky contract requires it. Do not mix in
unrelated DSP features, new backends, graph replacement or session
implementation. Complete required software gates before 5.10.6;
record deferred hardware checks and any explicit exceptions.

## 5.10.C6: operational robustness

Agreed on 2026-12-08 after the third independent review of 3315264.
The C5 checkpoint remains accepted and main remains at 5e432fe.
C6 is a bounded follow-up, not a reopening of C1–C5.

- C6a — Control transport resilience: isolate live HTTP failures from
  audio; bound admission and back off resource exhaustion; separate
  header and response deadlines; reclaim idle slots only after
  accepting a replacement; deterministic fault and timing regressions.
  Local corrected regression and all eight CI jobs passed (48017913892).
- C6b — Emergency control and diagnostics: independent per-instrument
  and global Panic without violating SPSC ownership; define pending
  event semantics, publication and regression coverage. Local software,
  macOS native acceptance and all eight CI jobs passed (48020351022).
  See architecture section 6.22 for the cancellation boundary and API
  contract. C6 consolidation complete at the recorded scope.

Other review findings remain tracked: document malformed-event
discard semantics; test render-batch forwarding and consider a
decorator helper; progressively extend TSan, RTSan and fuzzing; review
HTTP token/host/JSON refinements and diagnostic publication. No alpha
tag, new protocol, DSP scheduler or hardware guarantee is implied.
The maintainer requested a small independent WebUI refinement (piano
geometry and two QWERTY rows); local and all-eight-job CI acceptance
complete (48022468334), without changes to DSP/control semantics.

## 5.10.6: session configuration and persistence

After consolidation, design persistent resource/module identities
distinct from build-local IDs, versioned schema and explicit migration,
configuration validation, loading/saving, preset semantics and daemon
integration. Initial topology replacement can occur with the runtime
stopped. Parameter updates, compatible preset recall and session
replacement are different operations. JSON UTF-8 is selected for
session configuration, using a bounded private parser/writer isolated
in the setup-only session layer; no additional required dependency.

Avoid a separate synth-only server or mandatory daemon dependency.
Keep the in-tree HTTP subset and minimize dependencies. Future native
TCP, Unix sockets or WebSocket adapters are optional; share control
semantics and add platform abstraction only as needed.
Keep the Runtime Host reusable and frontend/IPC dependencies optional.
See ARCHITECTURE.md 6.2–6.4 for approved roles and future stream design.
The first vertical slice need not implement asynchronous file I/O,
arbitrary hardware channels, multiple clocks or a DAW.

Proposed implementation sequence (review and agree concrete contracts
before editing):

- 5.10.6a — Persistent Session Model: typed session definition,
  persistent graph/resource/module identity, versioned schema and
  setup-time validation/conversion to existing runtime definitions.
  Implemented in grafite::session; local and all-eight-job CI passed
  (48031881995). See architecture section 6.23.
- 5.10.6b — Serialization and File I/O: bounded UTF-8 JSON, explicit
  schema/format, deterministic round trip, untagged scalar options with
  registry-aware type resolution,
  staged file replacement and contextual errors. Revised local and
  all-eight-job CI passed (48046685515). See architecture section 6.24.
  Migrations
  are explicit future work; incompatible versions reject.
- 5.10.6c — Presets and Parameter State: sparse initial targets,
  compatible graph-local presets, stopped applied capture and explicit
  caller-owned requested snapshots. JSON/file helpers; implemented,
  local and all-eight-job CI passed (48076029742). See architecture
  section 6.25. Generic coordinated live recall/publication is separate.
- 5.10.6d — Session-aware grafited: generic session loading/hosting,
  resource discovery and symbolic control API, CLI load/save, null
  backend end-to-end checks and native trials where needed. Implemented
  as explicit --session mode; local software/native validation passed.
  CI 48078628804 all eight jobs successful.
  See GRAFITED_SESSION.md.
  Generic native playback initially stereo-only; physical MIDI,
  emergency control and coherent live publication are not generalized.
- 5.10.6e1 — Independent standalone synth: extract application code and
  assets, isolate daemon and synth targets, share lifecycle/transport.
  Accepted: maintainer checks and CI 48081853294 passed. Existing synth behavior preserved
  through grafite_synth. An external sessionctl client uses generic
  daemon routes without synth code.
- 5.10.6e2 — Generic module composition: coordinate provider registration,
  typed graph/voice templates, bounded expansion and explicit event,
  native MIDI, emergency and state capabilities. Reuse existing
  CompositeNode and PolyphonicVoiceNode; no synth-specific daemon factory.
  E2a: coordinated source-linked registration implemented; acceptance
  pending. Dynamic provider pinning remains a plugin-host milestone.
  E2b1: declarative composite templates and expanded structural limits.
  E2b2: declarative polyphony and voice/reserve expansion accounting.
  E2c1: explicit input capabilities, composition propagation and HTTP
  discovery; accepted after maintainer checks and eight-job CI.
  E2c2a: exclusive startup binding; local and physical MIDI acceptance;
  CI final macOS Release pending at candidate preparation.
  E2c2b: bounded consumer-side merge of independent source queues;
  implementation candidate awaiting validation.
  E2c3: explicit emergency control and coherent applied-state publication.
- 5.10.6e3 — Client SDK and independent orchestrated examples: reusable
  typed client API, discovery and control of two connected graphs in
  a precomposed session, with independent clients. No mandatory DSP
  library dependency or dual-mode standalone synth requirement.
  Dynamic creation and cross-client routing are later work.

See EXTENSION_ARCHITECTURE.md for the agreed two application models,
plugin direction, proposed resource/ABI contracts and acceptance gates.

Initial session replacement occurs only while stopped; build and validate
a candidate before committing changes. Do not persist numeric runtime
IDs, active voices, queued events, buffer contents, or credentials.
File I/O, parsing, migration, validation and resource construction are
control-side operations. No live graph replacement or multicore DSP in
this milestone; preserve the serial reference and future dependency
planning. This is a proposed breakdown, not a frozen API or schema.

## Longer-term priorities (order indicative)

- Local control credential usability: consider an optional private
  token file, secure creation/permissions, explicit rotation and
  existing environment-token compatibility. Keep credentials outside
  session files and version control. Omit --state for normal WebUI
  launch to avoid burying the token in periodic terminal output.

- Reusable module definitions and graph description/serialization
  beyond the initial composite node.
- Broader control model and real-time-safe state inspection.
- Optional logarithmic and exponential parameter smoothing policies.
- Expand DSP nodes incrementally; reusable synth, effects, mixer and
  analysis modules; editable routing and independent applications.
- Generalized multichannel hardware and mixed sources/sinks; async file
  read-ahead and recording FIFOs, EOF/drain/error semantics, sample-rate
  bridges, independent device clocks, safe analysis/history buffers.
- Distinct transport timeline and latency accounting; seeking, loops,
  multitrack recording/playback and automation. DAW is a possible
  external application, not an immediate core deliverable.
- Separate client SDK and offline Python bindings; shared semantic
  contracts without forcing embedded and remote APIs to coincide.
- Optional native plugin SDK/host: prototype versioned C ABI and
  compare CLAP/LV2 adapters; external contrib provider, trusted startup
  loading, then control-side catalog additions. No initial live unload.
- Dynamic graph orchestration: resource ownership and permissions,
  stopped revision-checked transactions, then bounded live handover
  and off-thread reclamation. Independent client lifecycle.
- More advanced DSP, clock-domain bridges, latency reporting, quality
  resampling, performance measurement and production hardening.
- Explicit multicore DSP execution milestone: retain serial reference
  execution and introduce a shared bounded executor incrementally
  (independent domain graphs, voice groups, then graph branches).
  SIMD is a distinct optimization. Design for future parallel execution
  now; implementation and default policy depend on profiling and
  real-time validation, not merely the number of available cores.

### Indicative post-5.10 sequence

The following sequence is planning guidance, not a frozen numbering or
release commitment. Revisit at milestone boundaries:

1. Native audio duplex, configurable block/lead/device buffering,
   physical latency measurement, multichannel buses and independent
   clocks; complete deferred ALSA acceptance and evaluate RT priority.
2. Multicore DSP executor as an explicit milestone (see architecture
   section 6.15), with serial fallback and deterministic reduction.
   Coordinate with buffer liveness and performance measurement.
3. Reusable DSP modules and regression tests; an effects rack shared by
   guitar and voice applications, a small software mixer, and
   measurement/analysis tools as an application and validation aid.
4. Transport, in-memory looper, asynchronous file I/O, sampler and a
   bounded multitrack recorder; full DAW/editor not an initial goal.
5. Plugin SDK/host and external contrib module, with ABI prototype
   and existing-format adapter evaluation; dynamic resource
   orchestration, initially stopped transactions. These may advance
   earlier once composition and client contracts are validated.
6. Optional CLAP/LV2 adapters and offline Python/NumPy bindings,
   additional transports and platform adapters as justified.
7. Stable public API, comprehensive manuals, packaging and releases.

Application priorities can overlap where shared modules suffice.
No immediate repository extraction, frozen plugin ABI,
mandatory GUI, or single flagship product is required. Preserve
native I/O and multicore milestones; revisit ordering explicitly
after 5.10.6e3, without treating plugin/orchestration work as an
automatic prerequisite for all parallel DSP development.

These items describe goals, not available APIs or release promises.
Control APIs, DSP nodes and bindings may develop in parallel after the
runtime foundation is stable. Any change in priority should be explicit.

## Ecosystem and packaging direction

The core repository has been transferred to
[grafite-audio/grafite](https://github.com/grafite-audio/grafite).
Continue unified development on develop while interfaces mature.
Keep library, daemon and application dependencies modular from the start.
Establish standalone library installation and external CMake consumption
(C5 portable package candidate), then extract independently versioned
packages when their contracts and
distribution needs justify it. The optional daemon, client tools,
applications, language bindings and specialized modules are candidates,
not immediate deliverables. Keep native backends with the core library.
This decision does not require repository extraction in milestone 5.10. See [architecture, section 6.1](ARCHITECTURE.md#61-repository-and-package-evolution).

## Documentation and user manual milestone

Once the library and tool interfaces reach adequate maturity, produce
comprehensive versioned documentation alongside releases. This is a
project deliverable, not just incremental developer notes:

- Library user guide: build/install, external CMake integration, quick
  start, complete worked examples and troubleshooting.
- C++ API and technical reference: public interfaces, ownership,
  errors, memory/threading, real-time guarantees and limitations,
  processing timelines, events, routing and backend contracts.
- DSP reference: equations, signal units, parameter ranges, numerical
  behavior, assumptions, algorithms and validation.
- Application/module developer guide: factories, graphs, runtime,
  custom components, integration patterns and extension contracts.
- Tool user manuals: grafited, CLI, frontend and future tools, with
  all supported options, configuration and reproducible workflows.
- Protocol/configuration reference: API, schemas, versions, security,
  error handling, compatibility and migration.
- Validation and diagnostics guide: test procedures, benchmarks,
  hardware setup, limitations and reproducible performance measures.

Prefer examples covered by automated tests, navigable online reference
and printable/exportable manuals. Select the documentation generator
and publication pipeline after API stabilization; no dependency added
now. Keep current architecture and development notes accurate in the
meantime. Track the manual milestone before a stable public release.

## Continuous engineering work

Maintain portable CI and local hardware checks; strengthen Release-mode
test assertions and allocation/concurrency instrumentation; clean up
obsolete scaffolding, clarify io/backend layout when adding new backends,
and measure latency rather than inferring it from FIFO occupancy.
Keep documentation current with each validated increment.
