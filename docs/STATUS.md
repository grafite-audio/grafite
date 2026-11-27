# Development checkpoint

Updated: 2026-11-27.

## Last validated code baseline (5.5.5)

| Item | Value |
| --- | --- |
| Repository | klunk386/grafite |
| Development branch | develop |
| Code commit | a3642b32a2b12e8b91f9b28459907ec4cd49fc1f |
| CMake project version | 0.1.0 |
| Local Debug build / CTest | Successful, 28 registered tests, developer report |
| Remote CI | Successful |
| Hardware validation | 30 s adaptive CoreAudio Engine loopback, successful (monograph regression) |

[Baseline commit](https://github.com/klunk386/grafite/commit/a3642b32a2b12e8b91f9b28459907ec4cd49fc1f) ·
[CI run](https://github.com/klunk386/grafite/actions/runs/46071565884)

Hardware report (2026-11-27):

- Zero dropped input frames, overflow callbacks, underflow events/frames,
  recovery events, capture render errors and invalid output callbacks.
- 2815 capture callbacks and 2812 output callbacks; maximum gaps
  10.667 and 10.675 ms respectively.
- Post-warmup FIFO mean/stddev 5010.518/188.794 frames, range
  4564–5112; trend -2.671 frames/s.
- Adaptive correction mean/stddev 29.426/1.021 ppm, range
  27.693–31.225 ppm. Final reported correction 25.553 ppm.
- No steady-state or latency guarantee follows from this short run.
  Startup silence is excluded from playback underflow accounting.
- The previous 5.5.1 and 5.5.2 hardware regressions also passed.
  Their FIFO mean/stddev were 4993.524/201.256 and
  4991.077/203.313 frames respectively. The 600 s test on cb77b93
  (5.4.14) also passed. Local CMake's stale MacPorts gmake cache was
  resolved by regenerating CMake with /usr/bin/make.

All increments 5.5.1 through 5.5.5 have passed local software tests.
The connected multi-graph path has been validated by deterministic
software tests, not yet by a connected hardware example.

## Implemented architecture at the checkpoint

- ExecutionDomain owns fixed membership of compiled graphs with one
  shared sample timeline, domain-local typed graph IDs and qualified
  audio port addresses. All member graphs share sample rate and maximum
  block size.
- Structural validation and deterministic Kahn topological ordering
  reject invalid endpoints, incompatible channels, duplicate
  destinations and cycles. Fan-out is supported.
- The connected constructor compiles and installs the schedule and
  caches graph-owned source/destination buffer views. Runtime steps
  retain registration indices rather than CompiledGraph pointers.
- Transfers copy the valid sample prefix before each destination graph
  runs. The timeline advances once after all graphs. No extra block
  latency or extra audio storage; no runtime structural lookup.
- Routed inputs are exclusively supplied by the domain; writable
  public lookup rejects them. Unrouted inputs retain clear/fill
  semantics. Moves, reset, zero and variable blocks are covered by tests.
- Engine and existing backend/adapter APIs remain unchanged.
  The original monograph path remains supported.

See ARCHITECTURE.md sections 5.1–5.4 for detailed contracts.

## Implemented increment (5.5.6): pending validation

The current change implements distinct-source fan-in, canonical source
graph/port ordering, unity-gain summation directly in the existing
destination buffer, and setup-time copy/accumulate flags. Routed inputs
remain exclusive, and the single-source, zero-block and no-route paths
retain their previous behavior. No public API or backend changes.

The three existing domain connection, execution plan and audio routing
test executables have been extended. The registered CTest count remains
28. Local Debug CTest, remote CI and monograph CoreAudio regression
results for this increment are pending. The 5.5.5 baseline above remains
the last validated revision. Do not start 5.5.7 until validation.

## Acceptance criteria for 5.5.6

The approved contract is in ARCHITECTURE.md section 5.5.
The tests cover fan-in, combined fan-out/fan-in, separate destination
ports, source port identity, numerical results, descriptor permutations,
cycles, zero/variable blocks, move and reset, and unchanged single-source
behavior. Run full Debug CTest and the existing monograph hardware
regression after runtime changes. Check the CI result for the new
revision; no validation result is assumed.

Then (5.5.7) implement and validate a connected-domain end-to-end
hardware example through the existing AudioProcessor boundary.
Do not start that increment before 5.5.6 validation.

This checkpoint is suitable for resuming in a fresh development chat.
Use the repository docs and actual current files as the source of truth;
continue incremental commits to develop and local validation after each.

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
