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

## Latest software-validated increment (5.5.1)

- Code commit: [31f6615](https://github.com/klunk386/grafite/commit/31f661532b38fe276cd921ef83e5a7a8c72e1c8c).
- Local Debug CMake build and full CTest suite passed, as reported by
  the developer (24 registered tests).
- Initial local configuration failure was caused by a stale cached
  CMAKE_MAKE_PROGRAM (/opt/local/bin/gmake) after migration to a new Mac.
  Regenerating CMake configuration with /usr/bin/make resolved it;
  no repository change was required.
- [GitHub CI](https://github.com/klunk386/grafite/actions/runs/46067488279)
  completed successfully.
- The 30-second CoreAudio loopback on this code revision has not been
  explicitly reported. The previous hardware-validated baseline above
  is therefore retained; software validation is complete.

## Current increment (5.5.2, design)

The next increment prepares multi-graph identity and ownership, described
in [ARCHITECTURE.md, section 5.1](ARCHITECTURE.md#51-proposed-multi-graph-ownership-increment).
The design is a proposal for the next implementation, not a new runtime
feature. No source changes have been made in this documentation increment.

Before introducing a new runtime implementation, complete the outstanding
CoreAudio loopback on the software-validated baseline. Then implement
fixed graph membership at construction, domain-local typed IDs and
qualified port lookup, common block execution for independent graphs,
and focused tests. Keep Engine and its callers unchanged.

Do not add graph connections, a routing/mixing plan, dynamic membership,
a new thread or a new backend in that increment. Validate the complete
suite and hardware loopback before moving to inter-graph dependencies.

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
