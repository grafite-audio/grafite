# Development checkpoint

Updated: 2026-11-27.

## Last validated code baseline (5.5.1)

| Item | Value |
| --- | --- |
| Repository | klunk386/grafite |
| Development branch | develop |
| Code commit | 31f661532b38fe276cd921ef83e5a7a8c72e1c8c |
| CMake project version | 0.1.0 |
| Local Debug build / CTest | Successful, 24 registered tests, developer report |
| Remote CI | Successful |
| Hardware validation | 30 s adaptive CoreAudio Engine loopback on new Mac, successful |

[Baseline commit](https://github.com/klunk386/grafite/commit/31f661532b38fe276cd921ef83e5a7a8c72e1c8c) ·
[CI run](https://github.com/klunk386/grafite/actions/runs/46067488279)

Local CMake configuration initially referenced the old MacPorts gmake;
regeneration with /usr/bin/make resolved it without repository changes.

Hardware report (2026-11-27, code unchanged by adf10e0 documentation):

- Zero dropped input frames, overflow callbacks, underflow events/frames,
  recovery events, capture render errors and invalid output callbacks.
- 2815 capture callbacks and 2813 output callbacks; maximum gaps
  10.667 and 10.674 ms respectively.
- Post-warmup FIFO mean/stddev 4993.524/201.256 frames, range
  4564–5112; trend -2.021 frames/s.
- Adaptive correction mean/stddev 29.426/1.021 ppm, range
  27.693–31.225 ppm. Final reported correction 21.369 ppm.
- No steady-state or latency guarantee follows from this short run.
  Startup silence is excluded from playback underflow accounting.
- Previous 600 s hardware validation on cb77b93 (5.4.14) also reported
  no underflow, overflow or dropped frames.

## Current increment (5.5.2)

Fixed multi-graph ownership is implemented, pending local validation.
See [ARCHITECTURE.md section 5.1](ARCHITECTURE.md#51-multi-graph-ownership-increment).

- Domain-local IDs and qualified audio addresses in domain_io.hpp.
- ExecutionDomain owns a primary graph and optional additional graphs,
  validates common sample rate/block size and processes them serially
  against one timeline. Engine and backend APIs are unchanged.
- New multigraph test target; 25 total CTest targets expected.
- No inter-graph connections, mixing, dependency scheduler, dynamic
  membership or new audio storage.

Acceptance: Debug build and full CTest suite, then 30 s CoreAudio
Engine loopback as a regression check of the existing monograph path.
The independent multi-graph path is covered by deterministic software
tests, not the current hardware example. Record observed results before
starting connection validation (5.5.3).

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
