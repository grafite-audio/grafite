# Development checkpoint

Updated: 2026-11-27.

## Last validated code baseline (5.5.2)

| Item | Value |
| --- | --- |
| Repository | klunk386/grafite |
| Development branch | develop |
| Code commit | d75cbbb64b6c34553265e3e13867447ef0d4d4ce |
| CMake project version | 0.1.0 |
| Local Debug build / CTest | Successful, 25 registered tests, developer report |
| Remote CI | Successful |
| Hardware validation | 30 s adaptive CoreAudio Engine loopback, successful |

[Baseline commit](https://github.com/klunk386/grafite/commit/d75cbbb64b6c34553265e3e13867447ef0d4d4ce) ·
[CI run](https://github.com/klunk386/grafite/actions/runs/46069537433)

Hardware report (2026-11-27):

- Zero dropped input frames, overflow callbacks, underflow events/frames,
  recovery events, capture render errors and invalid output callbacks.
- 2815 capture callbacks and 2812 output callbacks; maximum gaps
  10.667 and 10.674 ms respectively.
- Post-warmup FIFO mean/stddev 4991.077/203.313 frames, range
  4565–5112; trend -1.723 frames/s.
- Adaptive correction mean/stddev 29.426/1.021 ppm, range
  27.693–31.225 ppm. Final reported correction 25.553 ppm.
- No steady-state or latency guarantee follows from this short run.
  Startup silence is excluded from playback underflow accounting.
- The previous 5.5.1 software/hardware baseline (31f6615) also passed;
  FIFO mean/stddev 4993.524/201.256, trend -2.021 frames/s.
  A stale local MacPorts gmake cache was resolved by regenerating CMake
  with /usr/bin/make. The 600 s test on cb77b93 (5.4.14) also passed.

The independent multi-graph path was validated by deterministic tests;
the hardware example remains a monograph regression test.

## Latest software-validated increment (5.5.4)

- Code commit: [dd70036](https://github.com/klunk386/grafite/commit/dd70036098be4f0b073a06bfaeb7947b7cdc87f1).
- Local Debug build and full CTest suite passed (27 registered tests),
  as reported by the developer.
- [GitHub CI](https://github.com/klunk386/grafite/actions/runs/46071107416)
  completed successfully. 5.5.3 also passed local tests and CI.
- No new hardware run required for the setup-only increments; the last
  hardware baseline remains 5.5.2.

## Current increment (5.5.5)

Connected domain scheduling and same-block audio routing implemented,
pending validation. See ARCHITECTURE.md section 5.4.

- New three-argument ExecutionDomain constructor compiles and installs
  a fixed schedule with cached source/destination buffer views.
- Runtime steps hold registration indices, not CompiledGraph pointers.
  Buffer storage remains graph-owned; no extra audio buffers.
- Single-source routed inputs are exclusive to the domain. External
  input lookup rejects them; every valid sample is copied before
  destination processing. Fan-out works, fan-in remains rejected.
- Shared setup compiler in core/detail avoids circular header
  dependencies and preserves existing public validation/order functions.
- New domain_audio_routing test; 28 total CTest targets expected.
- Engine, graph compilation and hardware adapter APIs unchanged.

Acceptance: complete Debug CMake build and CTest; repeat 30 s CoreAudio
Engine loopback as monograph regression. Connected-domain tests exercise
reverse registration order, current-block stereo transfer, fan-out,
silence, variable/zero blocks, moves/reset and invalid configurations.
No connected hardware example yet. Next (5.5.6): explicit fan-in mixing
semantics, followed by multigraph end-to-end hardware validation (5.5.7).
Consider a fresh development chat after recording validation; all current
context is in the repository documentation.

## Known technical debt (not immediate blockers)

- Test assertions can be disabled in Release builds; CI currently uses
  Debug. Real-time allocation and concurrency instrumentation is pending.
- CoreAudio capture is mono and playback stereo planar in the prototype;
  general device/channel support is future work.
- Linear resampling is a validation mechanism, not the final high-quality
  audio resampler. Callback gap diagnostics do not measure DSP execution
  duration or end-to-end latency.
- CompiledGraph currently clears full output buffers even for smaller
  blocks; potential optimization, not part of the domain refactor.
- Backend layout contains empty scaffolding in src/backend and
  include/grafite/backend. A tracked .DS_Store and develop/WRITE_TEST.md
  are cleanup candidates. Neither affects the next code increment.

No source defect requiring a change of direction was established by the
static review. This is not a comprehensive real-time safety certification.
