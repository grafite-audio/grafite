# Development checkpoint

Updated: 2026-11-27.

## Last validated code baseline (5.5.6)

| Item | Value |
| --- | --- |
| Repository | klunk386/grafite |
| Development branch | develop |
| Code commit | 5358ec9e6318ee55870236a95bc058184db2a271 |
| CMake project version | 0.1.0 |
| Local Debug build / CTest | Successful, 28 registered tests, developer report |
| Remote CI | Successful |
| Hardware validation | 30 s adaptive CoreAudio Engine loopback, successful (monograph regression) |

[Baseline commit](https://github.com/klunk386/grafite/commit/5358ec9e6318ee55870236a95bc058184db2a271) ·
[CI run](https://github.com/klunk386/grafite/actions/runs/46072550580)

Hardware report (2026-11-27):

- Zero dropped input frames, overflow callbacks, underflow events/frames,
  recovery events, capture render errors and invalid output callbacks.
- 2815 capture callbacks and 2812 output callbacks; maximum gaps
  10.667 and 10.674 ms respectively.
- Post-warmup FIFO mean/stddev 5000.092/197.190 frames, range
  4564–5112; trend -1.412 frames/s.
- Previous 5.5.5 FIFO mean/stddev: 5010.518/188.794 frames;
  trend -2.671 frames/s; no callback errors or frame loss.
- Adaptive correction mean/stddev 29.426/1.021 ppm, range
  27.693–31.223 ppm. Final reported correction 25.553 ppm.
- No steady-state or latency guarantee follows from this short run.
  Startup silence is excluded from playback underflow accounting.
- The previous 5.5.1 and 5.5.2 hardware regressions also passed.
  Their FIFO mean/stddev were 4993.524/201.256 and
  4991.077/203.313 frames respectively. The 600 s test on cb77b93
  (5.4.14) also passed. Local CMake's stale MacPorts gmake cache was
  resolved by regenerating CMake with /usr/bin/make.

All increments 5.5.1 through 5.5.6 have passed local software tests.
The connected multi-graph path has been validated by deterministic
software tests, not yet by a connected hardware example.

## Implemented architecture at the checkpoint

- ExecutionDomain owns fixed membership of compiled graphs with one
  shared sample timeline, domain-local typed graph IDs and qualified
  audio port addresses. All member graphs share sample rate and maximum
  block size.
- Structural validation and deterministic Kahn topological ordering
  reject invalid endpoints, incompatible channels, duplicate
  source/destination address pairs and cycles. Fan-out and fan-in
  are supported.
- The connected constructor compiles and installs the schedule and
  caches graph-owned source/destination buffer views. Runtime steps
  retain registration indices rather than CompiledGraph pointers.
- Transfers copy the first contributor and accumulate subsequent
  contributors in canonical source graph/port order at unity gain.
  The timeline advances once after all graphs. No extra block
  latency or extra audio storage; no runtime structural lookup.
- Routed inputs are exclusively supplied by the domain; writable
  public lookup rejects them. Unrouted inputs retain clear/fill
  semantics. Moves, reset, zero and variable blocks are covered by tests.
- Engine and existing backend/adapter APIs remain unchanged.
  The original monograph path remains supported.

See ARCHITECTURE.md sections 5.1–5.5 for detailed contracts.

## Implemented increment (5.5.7): pending validation

DomainAudioProcessor binds backend buses to qualified domain addresses
at setup, clears unbound inputs, copies external data and invokes
the domain once per block. The CoreAudio Engine loopback now also
accepts --multigraph, exercising a four-graph diamond with fan-out,
fan-in and a nominal overall gain of 0.02. The default monograph
mode, backend configuration and monitoring remain unchanged.
The new portable domain_audio_processor test exercises the same
diamond and the FIFO-to-domain chain; expected CTest count is 29.

Run Debug CTest and check CI, then run both modes with the same devices:

```sh
./build/grafite_coreaudio_engine_loopback \
    --monitor --drift --duration 30 --window 10
./build/grafite_coreaudio_engine_loopback \
    --multigraph --monitor --drift --duration 30 --window 10
```

Check audible output, all error counters, FIFO statistics, and the
post-stop domain timeline against final requested output frames.
Repeat a 600-second connected run for sustained operation if the
short tests pass. No 5.5.7 validation result has yet been reported.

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
