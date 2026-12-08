# Development workflow and conventions

## Branch and change policy

The canonical repository is https://github.com/grafite-audio/grafite.
The active development branch is develop. The repository's main branch
is a validated checkpoint; synchronize it only on explicit authorization,
using fast-forward when possible. Never rewrite history or publish
releases implicitly. Continue subsequent development on develop.
The working method is direct GitHub collaboration with local builds and
hardware tests performed by the developer.

Use develop directly for ordinary sequential increments. A separate
branch is an exception, justified by a substantial refactor, an
incompatible API change, experimental work or independent parallel
work. Do not create a branch merely because the next increment needs
validation; coherent commits already provide recoverable checkpoints.
Develop may briefly contain the current unvalidated increment. Repair
failures there before advancing functionality. Main remains the
explicitly accepted stable checkpoint.

Record local and CI results separately. A cancelled or queued runner
is missing evidence, not a failed test or a pass. Retry incomplete
jobs as appropriate; a later full CI run on a descendant can validate
the combined state. With complete local acceptance and no known CI
failure, integrate the locally validated increment and run the full
matrix on develop rather than proliferating branches. Resolve actual
regressions before proceeding. Require a fully successful applicable
CI matrix and local acceptance before promoting main.

For each increment:

1. Read the actual remote develop or agreed candidate HEAD, relevant source and tests; consult
   [architecture](ARCHITECTURE.md), [roadmap](ROADMAP.md) and
   [checkpoint](STATUS.md). Never use stale line numbers or infer local
   modifications from prior chat.
2. Agree on a bounded change and its acceptance criteria. Separate
   architectural decisions from implementation and unresolved proposals.
3. Apply contextual changes against the verified commit. Keep a coherent
   increment in a single commit when practical; avoid unrelated edits.
   Check the branch head before updating it. Do not force-push.
4. Report the commit, changed files, behavior and test commands, including
   risks or tests not run. Remote CI is not a substitute for local testing.
5. The developer synchronizes, builds and runs tests. Do not advance to the
   next functional milestone until required results are confirmed or failures resolved.
6. Record validated progress and next gate once in STATUS.md. Update
   the authoritative subsystem/reference only when behavior changes;
   roadmap only for planned scope; ADR for durable architectural decisions.

Prefer complete functional increments over micro-increments. Combine
closely coupled API declarations, implementation, tests and relevant
documentation when they share one acceptance gate. Split changes at
independent architectural contracts, risky runtime transitions or
validation dependencies. Never reduce test coverage or advance an
unvalidated code increment merely to shorten the workflow.

For a local patch fallback, use unique contextual anchors or a unified diff
against an explicitly verified base commit. Do not rely on line numbers
alone. A custom runner is not required for the current GitHub workflow.

## Test and diagnostic policy

Use always-active checks that evaluate each operand once; keep setup
and mutation statements explicit. Do not globally undefine NDEBUG in Release: library Release semantics
must be tested as shipped. Keep test tooling internal; configure
sanitizers and warnings on project-owned targets, not imposed on
external consumers. Keep CMake 3.16, C++20 and existing GCC 10
compatibility; feature-detect optional compiler-specific instrumentation.
ASan/UBSan, TSan and RTSan require separate appropriate configurations.
Sanitizer success is not a guarantee of deadline compliance.

### Always-active C++ test checks

Use tests/support/check.hpp in C++ test translation units.
GRAFITE_CHECK evaluates its expression once in Debug and Release.
GRAFITE_CHECK_MSG supplies contextual diagnostics.
GRAFITE_CHECK_NEAR(actual, expected, tolerance) uses a finite,
nonnegative absolute tolerance and rejects NaN and infinity.
Each argument is evaluated once; argument evaluation order is not
specified. Keep existing comparison semantics when migrating legacy
tests (for example strict inequalities and exact equality). Prefer
explicit setup and mutation statements when they improve readability.
Checks exit with failure rather than throwing catchable exceptions;
they are test-only and must not be used in production processing.
Do not globally undefine NDEBUG.

CTest check_support and check_support_negative validate the facility,
including subprocess exit status and diagnostics. The Release
configuration verifies that NDEBUG is defined. Run CTest in both
Debug and Release. CI covers Linux GCC/Clang and Apple Clang in both
configurations, with Python and Node.js regression steps.

### Optional diagnostic builds

All diagnostic options default to OFF. Use separate build directories.
GRAFITE_ENABLE_WARNINGS enables -Wall -Wextra -Wpedantic on GCC/Clang
(or /W4 on MSVC); GRAFITE_WARNINGS_AS_ERRORS adds -Werror or /WX
only when warnings are enabled. Existing warnings are not suppressed.
The ASan/UBSan CI reports warnings without making them fatal.

GRAFITE_ENABLE_ASAN and GRAFITE_ENABLE_UBSAN may be combined.
GRAFITE_ENABLE_TSAN and GRAFITE_ENABLE_RTSAN each require a separate
build. Requested sanitizers must pass compile/link feature detection;
unsupported requests are errors, never silently uninstrumented builds.
RTSan also checks the Clang nonblocking attribute and runtime feature.
All concrete project targets receive private diagnostic flags, not
grafite_core's INTERFACE. For instrumented static backend archives,
the final executable must link the matching runtime; use normal
unsanitized builds for external consumption.

Example (Linux/macOS with supported GCC or Clang):

```sh
cmake -S . -B build-asan \
    -DCMAKE_BUILD_TYPE=Debug \
    -DGRAFITE_ENABLE_WARNINGS=ON \
    -DGRAFITE_ENABLE_ASAN=ON \
    -DGRAFITE_ENABLE_UBSAN=ON
cmake --build build-asan --parallel 4
ctest --test-dir build-asan --output-on-failure
```

For TSan configure build-tsan with GRAFITE_ENABLE_TSAN=ON alone.
CI exercises the portable event_ingress, timed_midi_input,
midi_packet_input, state_publication, shared_voice_parameters and
runtime_host tests. ASan+UBSan CI runs the normal instrumented suite
with ALSA null devices. TSan cannot certify absence of races outside
executed paths; report runtime startup failures rather than treating
them as passing tests.

With a compatible upstream Clang/compiler-rt configure build-rtsan
with GRAFITE_ENABLE_RTSAN=ON alone. The tests realtime_sanitizer and
realtime_sanitizer_negative mark the processing entry point with
[[clang::nonblocking]] and exercise both real graph processing and a
deliberate malloc violation. No production annotation is implied.
See https://clang.llvm.org/docs/RealtimeSanitizer.html.
RTSan is optional and not a mandatory default CI job.

The unsanitized UNIX processing_allocations test replaces global C++
allocation/deallocation operators in its own executable. It checks
interception first, then prepared single-graph and routed fan-in
processing with variable block lengths. It counts only calls on the
measured thread, not direct malloc/free, custom allocators or other
threads. Setup, destruction and test diagnostics are outside the
measured region. Do not equate this with a hard real-time guarantee.
tests/support/signal_metrics.hpp provides offline finite-sample
peak, RMS, DC, maximum absolute error and RMS error. Check nonfinite
counts explicitly: finite statistics exclude invalid samples.
Empty/all-invalid input has zero finite count and zero statistics;
length mismatch in comparisons is rejected. Existing oscillator
checks retain their original tolerances; the helpers add objective
regressions without introducing FFT or third-party dependencies.
Future fuzz harnesses can reuse deterministic fixtures and metrics;
no fuzz campaign is implied.

Maintain deterministic offline numerical and event regressions; use
tolerance-based cross-platform DSP checks and exact comparisons only
where justified. Reproduce external findings with focused tests before
claiming resolution. Record source inspection, reviewer-reported
experiments, CI, local software and native hardware validation as
distinct evidence. Do not publish third-party review texts or unverified probes without
explicit maintainer authorization; keep the dated assessment as the
working disposition. No claim of independent reproduction until performed.

## Audio robustness regression

Run the full Debug and Release suite, including audio_robustness,
output_protection and graph_event_io. Invalid requests must not
advance graph/FIFO state or drain pending events. Check tails and
strided views as well as null pointers and oversized requests.
Use the normal ASan/UBSan and TSan configurations. Read diagnostic
counters after stopping processing. Use the daemon's default output
protection for live playback; --output-protection=off is an explicit
bypass, suitable for controlled testing. The raw peak and nonfinite
statistics remain upstream of protection. Do not equate clipping
with dynamic limiting or absence of unsafe acoustic levels.

## Multi-instrument frontend regression

Run `node tests/runtime/grafited_web.cjs` (Node.js is optional and
development-only). CTest registers it when node/nodejs is found.
Use `grafite_synth --backend=null --instruments=4 --listen=8765 --state`
with GRAFITED_TOKEN set. In the browser, switch while holding a note
and after changing a parameter. Check distinct parameter targets,
voice release on the old resource, scoped panic and the single-
instrument configuration. The null backend does not validate sound,
physical MIDI, device deadlines or latency. Record these separately.

## Module registry regression

The module registry is setup-only. Run
`ctest --test-dir build -R '^module_registry$' --output-on-failure`
in Debug and Release, in addition to the complete regression.
The test covers native and custom factories, typed defaults, invalid
configuration, instance metadata and factory-created graph execution.
No physical audio or MIDI device is required.

## Declarative graph regression

Run `ctest --test-dir build -R '^graph_definition$' --output-on-failure`
in Debug and Release. The test uses in-memory recipes and verifies
numerical audio output, sample-accurate parameter events, event links,
independent graph instances and rejection of invalid definitions.
No hardware, external parser or configuration file is required.

## Declarative domain/runtime regression

Run `ctest --test-dir build -R '^runtime_definition$' --output-on-failure`
in Debug and Release. The test exercises the generic builders with a
deterministic offline driver through RuntimeSession, including qualified
routing, independent queues, ordered buses, reset and invalid recipes.
No audio device, MIDI controller or daemon is needed.

## Standalone declarative hosting regression

The standalone synth self-tests and HTTP integration must pass after
changes to the app-local factory or startup recipe. In Release run
`grafite_synth --self-test`, `grafite_synth --self-test-multigraph` and the
Python HTTP regression using the built executable. The graph_definition
test also covers whole-bus exposure and conflicts. The null backend
does not replace native audio and MIDI checks.

## Local build and verification

```sh
git fetch origin &&
git switch develop &&
git merge --ff-only origin/develop &&
git diff --check main...HEAD &&
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug &&
cmake --build build --parallel &&
ctest --test-dir build --output-on-failure &&
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release &&
cmake --build build-release --parallel &&
ctest --test-dir build-release --output-on-failure &&
python3 -m unittest discover -s tools/tests &&
node tests/runtime/grafited_web.cjs &&
git status &&
echo "ALL CHECKS PASSED"
```

With CMake/CTest 3.16–3.19, use the equivalent subshell command:

```sh
(cd build && ctest --output-on-failure)
```

This preserves the current shell directory. Select a C++20-capable
compiler at initial configuration; GCC 10.5 has been validated on
Linux Mint 20.3, while GCC 9.4 lacks std::span.

Resolve local uncommitted changes or divergence before pulling; never
discard them automatically. Test checks remain active in Debug and Release. CI builds/tests both
configurations on Ubuntu GCC, Ubuntu Clang and macOS Apple Clang. CoreAudio examples build on macOS only; execution on physical
audio devices is not covered by CI.

For changes touching the execution or I/O path, repeat the native loopback
with the same device/rate/buffer settings as the previous baseline:

```sh
./build/grafite_coreaudio_engine_loopback \
    --monitor --drift --duration 30 --window 10
```

Use a low speaker volume or headphones to avoid acoustic feedback.
Inspect input/output callback counts and errors, FIFO occupancy, drift,
dropped frames, underflow/overflow and recovery. Repeat the longer
600-second run when changing scheduling, clocks or buffering. Record
configuration and results rather than relying solely on a successful exit.
Hardware-dependent results must come from an actual local run.

For agreed candidate branches, substitute their branch and tracking ref,
and use the appropriate comparison base. Do not discard local
modifications, force-update or pop a safety stash.

## Repository layout

```text
include/grafite/      Portable public core, control, DSP, event, I/O,
                      runtime, session and backend declarations
src/backend/          Compiled native ALSA and CoreMIDI sources
apps/common/          Internal synthesis recipes and service infrastructure
apps/grafited/        Generic headless session host
apps/synth/           Independent standalone synth and browser UI
examples/             Offline/native programs and declarative sessions
tests/               Software, integration and consumer tests
tools/               Development/benchmark scripts and Python tests
cmake/               Diagnostics and package configuration
docs/                Current contracts, guides, decisions and history
bindings/python/     Planned bindings (placeholder)
CMakeLists.txt        Build and package entry point
```

Portable code must remain independent of native backends and service/UI
implementation. This layout is descriptive, not an installed API contract.

## Build options

CMake defines the portable `grafite::core` interface target (the existing
`grafite_core` target remains available in source builds). Standalone
defaults are listed below. When embedded through add_subdirectory, tests,
examples, native backends, daemon, synth and installation default to OFF.

- `GRAFITE_BUILD_TESTS` (default `ON`).
- `GRAFITE_BUILD_EXAMPLES` (default `ON`).
- `GRAFITE_BUILD_COREAUDIO` (default `ON`, macOS only; used by native
  examples, the daemon and standalone application).
- `GRAFITE_BUILD_COREMIDI` (default `ON`, macOS only).
- `GRAFITE_BUILD_ALSA` (default `OFF`, Linux only).
- `GRAFITE_BUILD_DAEMON` (default `ON`, optional generic grafited executable).
- `GRAFITE_BUILD_SYNTH` (default `ON`, independent standalone synth application).
- `GRAFITE_INSTALL` (default `ON`, portable core package).

Use [embedding](guides/embedding.md) for installed/source consumption,
[native validation](guides/native-validation.md) for audio/MIDI and
benchmarks, [standalone](guides/standalone.md) for the synth's CLI,
HTTP/WebUI and hardware emergency checks, and
[generic daemon](GRAFITED_SESSION.md) for session hosting.

## Portable package and external consumption

Standalone builds enable installation by default. Embedded builds
default to only the portable core; explicitly opt into other targets.
Use the same grafite::core target in both modes. The first package
installs portable headers and metadata, not native backend archives or
grafited. Do not treat 0.x exact-version matching as a stable ABI.

```sh
ctest --test-dir build-release --output-on-failure \
    -R '^(installed_consumer|subproject_consumer)$'
```

These tests configure separate projects and execute a sample-accurate
gain/event regression. The install test stages and relocates its
prefix inside the build directory (no sudo or system install).
For manual install, follow the [embedding guide](guides/embedding.md). Keep install directory settings
relative for relocatable packages. Test names remain stable even where
simple declarations share grafite_add_core_test.

## Code conventions

- C++20, CMake, portable core, explicit platform isolation.
- Match surrounding source layout: four-space indentation, snake_case
  methods/variables, PascalCase types, lower-case snake_case filenames,
  include guards and existing namespaces (grafite, grafite::io,
  grafite::event as appropriate).
- Use English code comments and documentation, Doxygen-style public
  API comments, existing copyright/project header and SPDX
  LGPL-3.0-or-later for new C++ source files.
- Prefer explicit ownership (RAII, move-only owning objects, non-owning
  buffer views) and typed identifiers. Document lifetime, preconditions,
  thread context, allocation and exception contracts.
- Keep real-time paths allocation-free, non-blocking and noexcept;
  perform potentially failing setup on the control side. Avoid hidden
  I/O, logging, structural lookups or unsafe concurrent state access.
- Preserve variable-block and zero-frame semantics. Do not introduce
  unnecessary intermediate buffering or fixed channel assumptions in
  the portable DSP core.
- Add focused deterministic tests for behavior, boundary conditions and
  regressions. Use the existing test organization and CTest naming
  patterns; introduce tooling/dependencies only with justification.

The existing project is predominantly header-only (grafite_core is an
INTERFACE CMake target). Do not reorganize into compiled libraries as part
of an unrelated increment. Actual compatibility shims remain.

## Typed session definitions

Include grafite/session/session_definition.hpp and register the module
factories and their semantic contracts explicitly. For session-aware built-ins use session::register_builtin_provider with
ModuleCatalog. Independent dsp::register_builtin_modules and
session::register_builtin_contracts remain supported. See
tests/session/test_session_definition.cpp for complete construction,
validation and actual sample-accurate rendering without a daemon.
Run ctest -R '^session_definition$' in Debug and Release. The installed
portable headers remain available through grafite::core.

For manual credentials see the [standalone guide](guides/standalone.md).
Never store a token in a session or commit it to Git.

## Session JSON and file I/O

See SESSION_FORMAT.md for format conventions and the sample session.
Use session::serialize_session / deserialize_session for in-memory
configuration and session::save_session / load_session for files.
Prefer deserialize_session(text, registry) and load_session(path,
registry) for user-edited input; registry-free decoding preserves
the lexical variant and direct C++ APIs retain exact type checking.
Run ctest -R '^session_(definition|serialization)$' in Debug and
Release, plus both portable consumer tests. JSON parsing is bounded;
semantic validation remains an explicit SessionBuilder operation.
Do not parse or build an untrusted graph without application resource
limits, and never call file I/O from the processing thread.

## Presets and initial parameter targets

Use session::capture_applied_state after stopping all processing and
event producers, or supply a coherent controller/published snapshot
to make_preset. Never use requested targets as if they were applied.
with_preset validates a private definition overlay; build a fresh
runtime for recall. See SESSION_FORMAT.md and tests/session/test_preset.cpp.
Run ctest -R '^session_(definition|serialization|preset)$' plus the
portable consumer tests. No native device is required.

## Generic daemon sessions

Run grafited --backend=null --session=examples/session/monophonic.session.json
--seconds=1 for a device-free smoke check. For interactive native
playback and symbolic HTTP routes see GRAFITED_SESSION.md. The external
client regression is grafited_session_http. Do not mix --session with legacy instrument flags; use explicit
--midi-source or --merge-midi-source for generic MIDI binding. The full WebUI is now
launched through grafite_synth; all previous
synth options remain there. Historical test names are retained.

## Independent application builds

GRAFITE_BUILD_DAEMON and GRAFITE_BUILD_SYNTH are independent options,
both enabled in standalone builds and disabled in subproject defaults.
Set both OFF for core-only packaging. grafited requires --session;
grafite_synth retains the previous synth flags, WebUI and self-tests.
Use the same environment token and port as before. The standalone
synth is an independent standalone reference, not required to become
a daemon client. See GRAFITED_SESSION.md for sessionctl and ROADMAP.md
for future milestones.

## Extension development

Follow [extension contracts](architecture/extensions.md) for ownership, dependency boundaries,
provider registration, typed composition, and the [extension ADR](decisions/0006-extension-boundaries.md).
New application clients must not access mutable DSP state or become
additional SPSC producers. Plugin experiments must use trusted code,
preserve setup/processing ownership and pass external-consumer,
numerical, allocation and lifetime regressions before ABI freeze.
Do not implement dynamic graph replacement as an incidental plugin
loading feature. Keep platform loaders and client transports optional.
Check the current acceptance gate in STATUS.md before functional work.

## Focused session and source regressions

## Coordinated provider registration

Use session::ModuleCatalog in session-aware hosts. Register the built-in
provider through session::register_builtin_provider; source-linked
providers submit a batch of ModuleRegistration values. Keep registry
and contracts available as const setup-side references; do not retain
builders across successful catalog mutations. Low-level independent
registry/contract APIs remain supported. Run module_catalog, existing
session tests and both external consumer tests in Debug and Release.
No device or acoustic verification is required for this increment.

## Declarative composite sessions

Run session_composition in Debug and Release, in addition to the complete
suite. It checks out-of-order nested templates, sample-accurate control,
independent instances, applied target capture, JSON round-trip, limits,
cycle/identity/version rejection and construction after catalog teardown.
No native hardware is required.

## Declarative voice sessions

Run session_voice_composition in both build modes. It checks JSON,
voice/reserve bounds, structural expansion, required voice outputs,
shared parameter schema, sample-timed MIDI and parameter events,
silence outside note lifetimes, stopped target capture and catalog
lifetime. No native hardware required. Linux CI remains required.

## Declarative mono/poly session integration

The public examples/session/polyphonic.session.json fixture is exercised
by grafited_polyphonic_session_smoke and grafited_polyphonic_session_http.
The generic HTTP test runs both mono and poly examples with an independent
monitor graph, sends notes, changes a symbolic parameter, checks rendered
peak and applied-state persistence, and reloads the saved session. The
ordinary composition regression also rejects unused cyclic templates.
Native hardware is not required for these checks.

## Explicit control capability regression

Existing session_definition, session_composition and
session_voice_composition tests check configured receiver metadata,
unclassified provider event routing, mixed capabilities, descriptor
mismatch rejection, nested MIDI and parameter capabilities, fan-out
and unconnected boundaries, and composite factory capability changes.
The generic daemon mono/poly HTTP tests check explicit capability
discovery, rejection of MIDI on a misleadingly named unexposed parameter
input and an orphan input, and successful existing note/control
operations and persistence. Run Debug and Release, Python, Node and CI. Native hardware is not required.

## Exclusive source ownership regression

The session_sources test inspects native and service adapter ownership
without opening devices, then simulates native MIDI and service parameter
submission on distinct queues against an explicit processing clock and
checks delivered events and nonzero DSP output. Generic daemon HTTP
tests verify source metadata and reject invalid CLI bindings before
native enumeration. Native device operation and
shutdown diagnostics require separate physical acceptance; CI is not a
hardware test. No concurrent producer access is introduced.

## Shared ingress regression

The event_ingress test now covers timestamp/FIFO/source tie ordering,
late events, block-end retention, combined overflow, source limits,
reset and simultaneous independent producer threads. session_sources
exercises shared native and virtual adapters offline; generic HTTP tests
reject incompatible source plans before opening devices. Native multi-source tests and performance
measurements are separate; bounded operation is not a deadline claim.

## Generic host output mute regression

Run output_mute (including targeted TSan) and session_sources in Debug
and Release. Check exact ramp samples across heterogeneous buses,
variable/zero/invalid blocks, nonfinite containment, reversal,
idempotence, supersession, completion and concurrent control. The
session_sources regression verifies a full future service queue
cannot block mute and an independent native queue still delivers
while silent, followed by audible unmute. The mono/poly HTTP
integration exercises authenticated mute/unmute and discovery,
including parameter/MIDI operations during mute. No native device
or physical latency claim.

## Scoped emergency regression

The session_sources regression checks explicit prepared polyphonic
capability, coalesced requests, zero/invalid blocks, cancellation
of service and native future events, preserved producer watermark
and applied parameter targets, and actual silence of the addressed
instrument. Generic mono/poly HTTP tests cover capability discovery,
authentication, unsupported/unknown resources and acknowledgement.
A concurrent producer/consumer regression checks total accepted versus
cancelled events after a final cancellation, with session_sources now
included in targeted TSan. No native hardware required. Scoped operations do not certify
global audio silence or atomic multi-source cancellation.

## Applied-state publication regression

runtime_host checks prepared read-only binding, invalid parameter IDs,
sealed setup and actual post-block targets across graphs. session_sources
checks initial unavailable state, scheduled future updates, publication
cadence, invalid/zero blocks, continued publication while muted and
concurrent coherent snapshot reads. Existing targeted TSan includes
both targets. Generic mono/poly HTTP tests verify initial and later
applied values and monotonically later snapshot frames, with rejected
requests and stopped capture tested separately. Snapshot publication
does not assert a physical timing or per-command acknowledgement.

## Local discovery regression

grafited_discovery and grafite_synth_discovery exercise automatically
generated independent credentials, owner-only permissions, unambiguous
and explicit multi-instance selection, authenticated shutdown, stale
lock detection after forced termination, restart, unsafe directory and
descriptor symlinks, invalid explicit tokens, and manual override.
Tests use a private temporary GRAFITE_RUNTIME_DIR. Existing manual HTTP
integration still verifies authentication and Host/Origin checks.
No physical audio or browser bootstrap is required. POSIX local
filesystem semantics are required; Windows discovery remains deferred.

## Host configuration regression

The portable host_config test covers strict typed fields, invalid
selectors, duplicate UID/name ambiguity, missing sources, index bounds
and requested ALSA size defaults. The two discovery integration tests
also launch from host JSON, reject bad schema/backend/credential
fields and exercise CLI listener/MIDI disable overrides before native
device enumeration. Actual UID persistence, physical device selection
and negotiated ALSA sizes require native testing. CoreAudio retains
the existing default output policy.

## Documentation maintenance

Read [index](INDEX.md). Each information type has one authoritative
location: current subsystem contract, format/API reference, operational
guide, decision, plan or checkpoint. Use English Markdown and relative
links. Rewrite current contracts in place rather than appending
increment history. Update STATUS once at each coherent acceptance gate;
archive closed validation narratives in history. Do not repeat CI IDs
in architecture, roadmap or ADRs. Keep review assessments distinct
from approved and implemented behavior.

Preserve complete original sources and relevant historical decisions
when reorganizing. Consult the [baseline manifest](history/2026-12-08-pre-consolidation/MANIFEST.md)
and [migration map](history/2026-12-08-documentation-map.md).
Check links, anchors, current source contracts, numeric limits and
example commands. Do not treat archive section headings as current
requirements. A documented validation not performed must remain
explicitly pending. See [AGENTS](../AGENTS.md) for concise contributor
entry instructions.
