# Development checkpoint

Updated: 2026-11-28.

## Last validated runtime baseline (5.5.7)

| Item | Value |
| --- | --- |
| Repository | grafite-audio/grafite |
| Development branch | develop |
| Code commit | a85aff3d09abeef7b95c765e2237b1a32a4fbf8d |
| CMake project version | 0.1.0 |
| Local Debug build / CTest | Successful, 29 registered tests, developer report |
| Remote CI | Successful |
| Hardware runtime | 30 s monograph, 30 s and 600 s connected four-graph adaptive CoreAudio loopbacks successful |
| Acoustic listening check | Pending; headphones/speakers unavailable during tests |

[Baseline commit](https://github.com/grafite-audio/grafite/commit/a85aff3d09abeef7b95c765e2237b1a32a4fbf8d) ·
[CI run](https://github.com/grafite-audio/grafite/actions/runs/46073334183)

Hardware report (2026-11-27):

| Metric | Monograph 30 s | Connected 30 s | Connected 600 s |
| --- | ---: | ---: | ---: |
| FIFO mean (frames) | 4955.462 | 4991.739 | 4748.760 |
| FIFO stddev (frames) | 226.618 | 203.380 | 246.221 |
| FIFO min/max (frames) | 4564 / 5112 | 4564 / 5112 | 4305 / 5112 |
| FIFO trend (frames/s) | -0.704 | -1.874 | -0.432 |
| Running drift snapshot (ppm) | 27.693 | 27.693 | 1.780 |
| Final drift correction (ppm) | 25.553 | 25.553 | -0.355 |
| Capture callbacks (pre-stop) | 2815 | 2815 | 56253 |
| Output callbacks (pre-stop) | 2812 | 2812 | 56250 |
| Maximum capture/output gap (ms) | 10.667 / 10.674 | 10.667 / 10.674 | 10.667 / 10.674 |
| Domain processed / final output requested frames | n/a | 1323706 / 1323706 | 26460941 / 26460941 |

All reported dropped frames, overflow callbacks, underflow events/frames,
recovery events, capture render errors and invalid output callbacks are
zero. Startup silence is excluded from playback underflow accounting.
The connected domain timeline exactly matches final output requested
frames. Pre-stop counters and post-stop frame totals are distinct.
The long-run window means show the FIFO approaching a more stable
occupancy and the adaptive correction decreasing; this is not a
general latency or hard real-time guarantee.

Previous 5.5.6 baseline: 5358ec9e6318ee55870236a95bc058184db2a271,
28 CTest tests and CI successful; 30 s monograph hardware regression
with zero reported errors, FIFO mean/stddev 5000.092/197.190 frames,
range 4564–5112 and trend -1.412 frames/s.
Previous 5.5.5 mean/stddev: 5010.518/188.794 frames; trend -2.671
frames/s. The earlier 5.5.1 and 5.5.2 regressions and 600 s test on
cb77b93 (5.4.14) also passed. Local CMake's stale MacPorts gmake cache
was resolved by regenerating CMake with /usr/bin/make.

All increments 5.5.1 through 5.5.7 have passed local software tests.
The connected multi-graph path has passed native hardware runtime
tests, but audible signal presence and quality have not been checked.

## Repository migration (2026-11-28)

Transferred the existing repository to the GRAFITE Audio organization.
GitHub repository ID 1399689099, develop HEAD
68d7d240f2bca52f499ca86ce75108ecdd7846bf and main HEAD
71250e74e4a3162b849369b5da26656d22a3910e matched their pre-transfer
values. The previous CI run remains accessible at the new URL.
The developer updated the local origin and confirmed successful fetch
and branch synchronization. GitHub integration is authorized for the
new organization. The runtime baseline above is unchanged.

The agreed strategy is to retain a unified core repository now and
introduce separate packages only as interfaces mature. See architecture
section 6.1 and the roadmap. The organization profile is separate from
the core repository; no application repositories are required now.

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

See ARCHITECTURE.md sections 5.1–5.6 for detailed contracts.

## Remaining check for 5.5.7

DomainAudioProcessor and the four-graph connected loopback passed
software and hardware runtime tests. The remaining check is a short
listening test with headphones or low speaker volume:

```sh
./build/grafite_coreaudio_engine_loopback \
    --multigraph --drift --duration 30 --window 10
```

Check audible microphone signal, continuity and absence of obvious
distortion or artifacts. No need to repeat the 600-second test unless
a problem emerges. Final summary (from "Mode:") and any error messages
are sufficient for routine regressions. Use --monitor and retain full
logs when investigating anomalies or drift transients.

After the acoustic check, close the execution-domain milestone and
review the ALSA backend plan before implementation.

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
