# Development workflow and conventions

Updated: 2026-11-28.

## Branch and change policy

The canonical repository is https://github.com/grafite-audio/grafite.
The active development branch is develop. The repository's main branch
is separate; do not merge, rewrite history or publish releases implicitly.
The working method is direct GitHub collaboration with local builds and
hardware tests performed by the developer.

For each increment:

1. Read the actual remote develop HEAD, relevant source and tests; consult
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
   next code increment until results are confirmed or failures resolved.
6. Record validated progress and the next step in STATUS.md. Update the
   architecture or roadmap when decisions change.

For a local patch fallback, use unique contextual anchors or a unified diff
against an explicitly verified base commit. Do not rely on line numbers
alone. A custom runner is not required for the current GitHub workflow.

## Local build and verification

```sh
git status --short
git switch develop
git pull --ff-only origin develop
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

With CMake/CTest 3.16–3.19, use the equivalent subshell command:

```sh
(cd build && ctest --output-on-failure)
```

This preserves the current shell directory. Select a C++20-capable
compiler at initial configuration; GCC 10.5 has been validated on
Linux Mint 20.3, while GCC 9.4 lacks std::span.

Resolve local uncommitted changes or divergence before pulling; never
discard them automatically. Debug mode is intentional because the existing
tests rely on assert. CI builds/tests Ubuntu GCC, Ubuntu Clang and macOS
Apple Clang. CoreAudio examples build on macOS only; execution on physical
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
of an unrelated increment. Existing empty source/backend directories are
scaffolding, not functioning backends.

## Documentation maintenance

README.md is the public entry point and brief status overview.
ARCHITECTURE.md defines durable contracts and distinguishes current from
future behavior. ROADMAP.md describes priorities. This file describes how
to work. STATUS.md is the rolling handover and validation checkpoint.
Avoid duplicated detailed architecture; link to the authoritative file.
Use ordinary English Markdown with relative repository links.
