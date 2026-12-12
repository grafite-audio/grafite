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
midi_packet_input, state_publication, shared_voice_parameters,
runtime_host, grafited_panic, output_mute and session_sources tests. ASan+UBSan CI runs the normal instrumented suite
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

## Local build and verification

Use build/ for Debug and build-release/ for Release on both macOS
and Linux. On Linux enable ALSA explicitly at configuration when
required. Diagnostic/package builds use separate named directories
(build-asan, build-tsan, build-rtsan, build-package); never reuse a
CMake cache across compilers or incompatible configurations. Existing
local build directories may be retained and substituted consistently.
The benchmark sweep tool has historical defaults; pass --build-dir
explicitly when using this convention.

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
src/session/          Compiled session/preset codec and private JSON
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
examples, tools, native backends, daemon, synth and installation default to OFF.
The static grafite::session target provides JSON codecs and migration;
embedded core-only consumers do not build it unless requested.

- `GRAFITE_BUILD_TESTS` (default `ON`).
- `GRAFITE_BUILD_EXAMPLES` (default `ON`).
- `GRAFITE_BUILD_COREAUDIO` (default `ON`, macOS only; used by native
  examples, the daemon and standalone application).
- `GRAFITE_BUILD_COREMIDI` (default `ON`, macOS only).
- `GRAFITE_BUILD_ALSA` (default `OFF`, Linux only).
- `GRAFITE_BUILD_DAEMON` (default `ON`, optional generic grafited executable).
- `GRAFITE_BUILD_SYNTH` (default `ON`, independent standalone synth application).
- `GRAFITE_BUILD_TOOLS` (default `ON`, migration CLI).
- `GRAFITE_INSTALL` (default `ON`, portable core and session package).

Use [embedding](guides/embedding.md) for installed/source consumption,
[native validation](guides/native-validation.md) for audio/MIDI and
benchmarks, [standalone](guides/standalone.md) for the synth's CLI,
HTTP/WebUI and hardware emergency checks, and
[generic daemon](GRAFITED_SESSION.md) for session hosting.

## Portable package and external consumption

Standalone builds enable installation by default. Embedded builds
default to only the portable core; explicitly opt into other targets.
Use grafite::core for DSP-only consumers or grafite::session for codecs
in either mode. The package installs portable headers, a static
session archive and metadata, not native backend archives or grafited.
Use matching architecture and compatible compiler/STL settings; do not
treat 0.x exact-version matching as a stable ABI.

```sh
ctest --test-dir build-release --output-on-failure \
    -R '^(installed_consumer|subproject_consumer)$'
```

These tests configure separate core-only and session consumers and
execute sample-accurate gain/event and external migration regressions. The install test stages and relocates its
prefix inside the build directory (no sudo or system install).
For manual install, follow the [embedding guide](guides/embedding.md). Keep install directory settings
relative for relocatable packages. Test names remain stable even where
simple declarations share grafite_add_core_test.

## Local benchmark reports

Keep generated reports and diagnostic logs under the Git-ignored
develop/output/ directory, not in the home directory or tracked docs.
Run from the repository root; the script builds source archives in
temporary directories and removes only its own temporary workspace.

```sh
mkdir -p develop/output/benchmarks
set -o pipefail
bash tools/benchmark_session_build.sh 28404a76 5358a261 4 2 \
    2>&1 | tee develop/output/benchmarks/grafite-s5a-benchmark.log
```

Record exact refs, compiler, configuration, trials and changes in STATUS.
The above reproduces S5's historical comparison; substitute explicit
refs for future experiments. Keep the raw report local.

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
portable headers remain available through grafite::core; JSON and
migration calls require linking grafite::session.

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
Automatic discovery is the default with --listen and no explicit token.
Use the same explicitly configured token/port only for manual mode.
The standalone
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

## Focused regression matrix

Use these selectors in both Debug and Release, in addition to the full
gate above. For example:

```sh
ctest --test-dir build --output-on-failure -R '^(runtime_host|session_sources)$'
ctest --test-dir build-release --output-on-failure -R '^(runtime_host|session_sources)$'
```

Each row gives a CTest regular expression for -R and the main acceptance
conditions. The CMake declarations are authoritative; optional tests
require their corresponding targets/dependencies. Review the selected
test count so an empty selection is not mistaken for success.

| Subsystem | CTest selector | Essential coverage |
| --- | --- | --- |
| Audio boundaries and robustness | `^(audio_robustness\|output_protection\|graph_event_io\|processing_allocations)$` | Invalid/zero/oversized blocks, null/strided views, tail preservation, no unintended event drain or state advance; raw metering, nonfinite containment, prepared allocation checks |
| Registry and providers | `^(module_registry\|module_catalog\|installed_consumer\|subproject_consumer)$` | Typed defaults and invalid options, metadata, actual factory graph execution, transactional provider registration, exact and declared minor compatibility, factory lifetime and external package consumption |
| Graph and domain composition | `^(graph_definition\|runtime_definition\|runtime_host\|composite_node\|domain_audio_routing)$` | Independent instances, sample-accurate events, qualified routing, ordered buses, reset, invalid recipes and whole-bus exposure conflicts |
| Session persistence | `^session_(definition\|serialization\|preset)$` | Typed validation, bounded parsing, round-trip, stopped applied targets, versioned preset overlay/rebuild, strict schema-2 versions, flattened identities and qualified endpoints; also run consumer tests |
| Explicit schema migration | `^schema_migration(_cli)?$` | Historical schema-1 fixtures, registry-aware and lexical conversion, preserved exact numeric tokens, strict rejection, sample equality and no overwrite |
| Hierarchy, voices and capabilities | `^session_(definition\|composition\|voice_composition)$` | Nested/out-of-order and unused cyclic recipes, bounds, reserve expansion, supported voice interface identity/version (including unused templates), explicit schema-2 voice references, required voice inputs/outputs, shared parameters, independent instances, catalog teardown, actual audio/target capture, metadata mismatch, mixed and unclassified capabilities, fan-out/unconnected inputs |
| Event ingress and source ownership | `^(event_ingress\|timed_midi_input\|midi_packet_input\|parameter_input\|session_sources)$` | Single producers, exclusive and shared adapters, timestamp/FIFO/source tie ordering, late/block-end events, capacity/overflow/reset, concurrent producers, clock-mapped delivery and real DSP output |
| Host mute and scoped emergency | `^(output_mute\|session_sources\|grafited_panic)$` | Heterogeneous buses, exact ramps, invalid/zero blocks, reversal/idempotence/supersession, full queues, continued DSP, explicit module capability, coalesced requests, future-prefix cancellation, preserved watermark/targets, concurrent accepted-versus-cancelled accounting |
| Published DSP state | `^(state_publication\|shared_voice_parameters\|runtime_host\|session_sources)$` | Prepared read-only bindings, invalid IDs, sealed setup, coherent sample-frame snapshots, future targets, cadence and unavailable initial values, mute continuity and concurrent reads |
| Internal session control | `^session_control# Development workflow and conventions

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
midi_packet_input, state_publication, shared_voice_parameters,
runtime_host, grafited_panic, output_mute and session_sources tests. ASan+UBSan CI runs the normal instrumented suite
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

## Local build and verification

Use build/ for Debug and build-release/ for Release on both macOS
and Linux. On Linux enable ALSA explicitly at configuration when
required. Diagnostic/package builds use separate named directories
(build-asan, build-tsan, build-rtsan, build-package); never reuse a
CMake cache across compilers or incompatible configurations. Existing
local build directories may be retained and substituted consistently.
The benchmark sweep tool has historical defaults; pass --build-dir
explicitly when using this convention.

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
src/session/          Compiled session/preset codec and private JSON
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
examples, tools, native backends, daemon, synth and installation default to OFF.
The static grafite::session target provides JSON codecs and migration;
embedded core-only consumers do not build it unless requested.

- `GRAFITE_BUILD_TESTS` (default `ON`).
- `GRAFITE_BUILD_EXAMPLES` (default `ON`).
- `GRAFITE_BUILD_COREAUDIO` (default `ON`, macOS only; used by native
  examples, the daemon and standalone application).
- `GRAFITE_BUILD_COREMIDI` (default `ON`, macOS only).
- `GRAFITE_BUILD_ALSA` (default `OFF`, Linux only).
- `GRAFITE_BUILD_DAEMON` (default `ON`, optional generic grafited executable).
- `GRAFITE_BUILD_SYNTH` (default `ON`, independent standalone synth application).
- `GRAFITE_BUILD_TOOLS` (default `ON`, migration CLI).
- `GRAFITE_INSTALL` (default `ON`, portable core and session package).

Use [embedding](guides/embedding.md) for installed/source consumption,
[native validation](guides/native-validation.md) for audio/MIDI and
benchmarks, [standalone](guides/standalone.md) for the synth's CLI,
HTTP/WebUI and hardware emergency checks, and
[generic daemon](GRAFITED_SESSION.md) for session hosting.

## Portable package and external consumption

Standalone builds enable installation by default. Embedded builds
default to only the portable core; explicitly opt into other targets.
Use grafite::core for DSP-only consumers or grafite::session for codecs
in either mode. The package installs portable headers, a static
session archive and metadata, not native backend archives or grafited.
Use matching architecture and compatible compiler/STL settings; do not
treat 0.x exact-version matching as a stable ABI.

```sh
ctest --test-dir build-release --output-on-failure \
    -R '^(installed_consumer|subproject_consumer)$'
```

These tests configure separate core-only and session consumers and
execute sample-accurate gain/event and external migration regressions. The install test stages and relocates its
prefix inside the build directory (no sudo or system install).
For manual install, follow the [embedding guide](guides/embedding.md). Keep install directory settings
relative for relocatable packages. Test names remain stable even where
simple declarations share grafite_add_core_test.

## Local benchmark reports

Keep generated reports and diagnostic logs under the Git-ignored
develop/output/ directory, not in the home directory or tracked docs.
Run from the repository root; the script builds source archives in
temporary directories and removes only its own temporary workspace.

```sh
mkdir -p develop/output/benchmarks
set -o pipefail
bash tools/benchmark_session_build.sh 28404a76 5358a261 4 2 \
    2>&1 | tee develop/output/benchmarks/grafite-s5a-benchmark.log
```

Record exact refs, compiler, configuration, trials and changes in STATUS.
The above reproduces S5's historical comparison; substitute explicit
refs for future experiments. Keep the raw report local.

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
portable headers remain available through grafite::core; JSON and
migration calls require linking grafite::session.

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
Automatic discovery is the default with --listen and no explicit token.
Use the same explicitly configured token/port only for manual mode.
The standalone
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

## Focused regression matrix

Use these selectors in both Debug and Release, in addition to the full
gate above. For example:

```sh
ctest --test-dir build --output-on-failure -R '^(runtime_host|session_sources)$'
ctest --test-dir build-release --output-on-failure -R '^(runtime_host|session_sources)$'
```

Each row gives a CTest regular expression for -R and the main acceptance
conditions. The CMake declarations are authoritative; optional tests
require their corresponding targets/dependencies. Review the selected
test count so an empty selection is not mistaken for success.

| Subsystem | CTest selector | Essential coverage |
| --- | --- | --- |
| Audio boundaries and robustness | `^(audio_robustness\|output_protection\|graph_event_io\|processing_allocations)$` | Invalid/zero/oversized blocks, null/strided views, tail preservation, no unintended event drain or state advance; raw metering, nonfinite containment, prepared allocation checks |
| Registry and providers | `^(module_registry\|module_catalog\|installed_consumer\|subproject_consumer)$` | Typed defaults and invalid options, metadata, actual factory graph execution, transactional provider registration, exact and declared minor compatibility, factory lifetime and external package consumption |
| Graph and domain composition | `^(graph_definition\|runtime_definition\|runtime_host\|composite_node\|domain_audio_routing)$` | Independent instances, sample-accurate events, qualified routing, ordered buses, reset, invalid recipes and whole-bus exposure conflicts |
| Session persistence | `^session_(definition\|serialization\|preset)$` | Typed validation, bounded parsing, round-trip, stopped applied targets, versioned preset overlay/rebuild, strict schema-2 versions, flattened identities and qualified endpoints; also run consumer tests |
| Explicit schema migration | `^schema_migration(_cli)?$` | Historical schema-1 fixtures, registry-aware and lexical conversion, preserved exact numeric tokens, strict rejection, sample equality and no overwrite |
| Hierarchy, voices and capabilities | `^session_(definition\|composition\|voice_composition)$` | Nested/out-of-order and unused cyclic recipes, bounds, reserve expansion, supported voice interface identity/version (including unused templates), explicit schema-2 voice references, required voice inputs/outputs, shared parameters, independent instances, catalog teardown, actual audio/target capture, metadata mismatch, mixed and unclassified capabilities, fan-out/unconnected inputs |
| Event ingress and source ownership | `^(event_ingress\|timed_midi_input\|midi_packet_input\|parameter_input\|session_sources)$` | Single producers, exclusive and shared adapters, timestamp/FIFO/source tie ordering, late/block-end events, capacity/overflow/reset, concurrent producers, clock-mapped delivery and real DSP output |
| Host mute and scoped emergency | `^(output_mute\|session_sources\|grafited_panic)$` | Heterogeneous buses, exact ramps, invalid/zero blocks, reversal/idempotence/supersession, full queues, continued DSP, explicit module capability, coalesced requests, future-prefix cancellation, preserved watermark/targets, concurrent accepted-versus-cancelled accounting |
| Published DSP state | `^(state_publication\|shared_voice_parameters\|runtime_host\|session_sources)$` | Prepared read-only bindings, invalid IDs, sealed setup, coherent sample-frame snapshots, future targets, cadence and unavailable initial values, mute continuity and concurrent reads |
 | Direct typed submission, rejection, ownership, mute and scoped emergency receipts/state without HTTP |
| Generic daemon | `^grafited_(session_smoke\|polyphonic_session_smoke\|session_http\|polyphonic_session_http\|requires_session\|discovery)$` | Mono/poly plus monitor graph, note/parameter output, save/reload, capability/source discovery and invalid plans, authenticated emergency and applied target acknowledgement boundaries |
| Standalone and HTTP/WebUI | `^(grafited_(self_test\|multigraph_self_test\|null_smoke\|local_http\|web_controller\|panic\|output_protection_off\|reject_conflicting_producers)\|local_http_resilience)$` | Independent instruments, self-tests, protocol/auth/Host/Origin checks, bounded peers/timeouts, scoped/global standalone Panic and UI behavior |
| Local host and discovery | `^(host_config\|grafited_discovery\|grafite_synth_discovery)$` | Strict schema, typed fields, UID/name ambiguity, index bounds, ALSA requested sizes, CLI overrides before enumeration, private permissions, cross-instance credential isolation, crash/stale/restart, explicit token compatibility |

The escaped pipes in the table are literal regular-expression
alternatives, not Markdown cell separators. The two HTTP integrations
and discovery tests require Python; frontend checks require Node.js.
Run `node tests/runtime/grafited_web.cjs` explicitly and
`python3 -m unittest discover -s tools/tests` as in the full gate.
TSan includes event ingress, runtime_host, grafited_panic, output_mute
and session_sources; consult the diagnostic build policy and actual CI
workflow for the complete target list.

Additional manual checks belong in the operational guides, not a new
regression heading per increment:

- [Native validation](guides/native-validation.md): loopback, real
  device timing and MIDI, negotiated ALSA sizes, UID persistence and
  multi-source native operation. Null backends are not acoustic tests;
  measure rather than infer deadlines or DAC latency.
- [Standalone](guides/standalone.md): self-test/multigraph self-test,
  browser resource switch with held notes and changed parameters,
  release on old resource, scoped Panic and single-instrument mode;
  explicit token mode for browser testing.
- [Daemon](GRAFITED_SESSION.md): native binding, host configuration,
  automatic local authentication, mono/poly parameter and MIDI control,
  mute, cancellation and scoped emergency. Host gate is not a hard
  acoustic safety guarantee. Keep raw diagnostics upstream of protection;
  read quiescent counters only after stop.

For provider work keep catalog/contract references setup-only; do not
retain builders across successful catalog mutation. Session builders
and factories must preserve independent prepared ownership. The
[session](architecture/session.md), [extension](architecture/extensions.md)
and [service](architecture/services-and-applications.md) references
contain the authoritative behavioral contracts.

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
