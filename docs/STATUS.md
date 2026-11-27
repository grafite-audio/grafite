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

## Current increment (5.5.3)

Declarative inter-graph audio connections and local structural validation
are implemented, pending software validation.

- DomainAudioConnection in domain_io.hpp.
- Read-only external audio port descriptions from CompiledGraph.
- Setup-only validate_domain_audio_connections() in domain_connections.hpp
  checks endpoints, direction, channel counts, no self-edges, and a
  single source per destination. Fan-out allowed.
- No runtime state, ownership or processing changes; connection sets
  are not installed. Multi-graph cycle checking belongs to the next
  plan-compilation increment.
- New domain_connections CTest target; 26 total expected.

Acceptance: complete Debug CMake build and CTest. No new hardware run
required for this metadata-only change. The next increment (5.5.4)
will construct a deterministic topological execution order, reject
cycles and preserve graph identity independent of schedule. Do not
activate audio routing until its buffer/transfer contract is implemented.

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
