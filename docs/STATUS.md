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

## Latest software-validated increment (5.5.3)

- Code commit: [1d2f643](https://github.com/klunk386/grafite/commit/1d2f6433340d2a733987ea7784d11bf45d1ddf95).
- Local Debug build and full CTest suite passed (26 registered tests),
  as reported by the developer.
- [GitHub CI](https://github.com/klunk386/grafite/actions/runs/46070430712)
  completed successfully.
- No new hardware run required for the metadata-only change. The
  hardware-validated baseline above remains applicable to the unchanged
  processing path.

## Current increment (5.5.4)

Topological execution-order compilation is implemented, pending tests.

- domain_execution_plan.hpp exposes compile_domain_execution_order().
- Reuses structural connection validation, then applies Kahn's
  algorithm with a minimum-ID ready queue. Includes isolated members
  and counts parallel port edges consistently.
- Rejects cycles at setup, returns every member ID once, preserves
  registration IDs and yields the same order for permutations of
  connection descriptors.
- New domain_execution_plan CTest target; 27 total expected.
- The returned order is not installed into ExecutionDomain yet. No
  runtime scheduling, graph ownership, DSP or audio transfer changes.

Acceptance: complete Debug CMake build and CTest. No new hardware run
required for this setup-only change. Next (5.5.5) bind a validated
schedule and cached audio views to the owning domain at construction,
define routed-input semantics and transfer samples within the block.
Validate actual DSP order and audio results before proceeding to mixing.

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
