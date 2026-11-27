# Development checkpoint

Updated: 2026-11-27.

## Last validated code baseline

| Item | Value |
| --- | --- |
| Repository | klunk386/grafite |
| Development branch | develop |
| Code commit | cb77b93195613fa6b8592db7e0562776036b1efa |
| Commit date | 2026-10-29 |
| Internal development increment | 5.4.14 (not a release version) |
| CMake project version | 0.1.0 |
| Local build / CTest | Successful, 23/23, reported by developer |
| Hardware validation | 30 s CoreAudio loopback successful; preceding 600 s run without underflow, overflow or dropped frames, as reported |
| Remote CI | Successful on baseline commit |

[Baseline commit](https://github.com/klunk386/grafite/commit/cb77b93195613fa6b8592db7e0562776036b1efa) ·
[CI run](https://github.com/klunk386/grafite/actions/runs/40965221509)

The 2026-11-27 documentation review confirmed the remote code baseline
and inspected core and I/O interfaces. It did not rerun local tests or
hardware. Documentation-only commits after this SHA do not by themselves
constitute new code validation. Startup silence is excluded from playback
underflow accounting. FIFO occupancy is not a measured end-to-end latency.

## Current increment

Single-graph ExecutionDomain implemented in the current code increment;
local validation is pending. The last validated baseline above remains
unchanged until results are reported.

- New core execution_domain.hpp owns one CompiledGraph and its timeline.
- Engine delegates its existing public API to the domain.
- Direct domain tests are registered in CMake (24 CTest targets expected).
- CompiledGraph, backend interfaces, audio adapters and DSP algorithms
  are unchanged.

Acceptance: complete Debug CMake build and CTest, followed by 30-second
CoreAudio Engine loopback under the existing validated configuration.
Repeat the long test where appropriate. Update this checkpoint only with
observed results. Do not start multi-graph scheduling until this
increment is validated.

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
