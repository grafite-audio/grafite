# Development checkpoint

Updated: 2026-12-07.

## Current checkpoint — start here

| Item | Value |
| --- | --- |
| Repository | grafite-audio/grafite |
| Active branch | develop |
| Latest locally validated software checkpoint | c262ddab910dda7aece8734144e64b6386316b55 |
| Latest validated CI | 47906863537, success (C3 corrected) |
| main (unchanged) | d4666f441a8c235465ce928daa8dfb5cb454f3be |
| 5.10.5a–f | Complete at recorded software/functional scope |
| 5.10.C1a | Local software and six-configuration CI passed |
| 5.10.C1b | Local macOS and eight-configuration CI passed |
| 5.10.C2 | Local tests, physical MIDI and CI passed |
| 5.10.C3 | Corrected local tests and CI passed |
| 5.10.C4 | Local tests and daemon checks passed; CI pending at verification |
| 5.10.C5 | Implementation candidate; local and CI validation pending |
| Next after C5 acceptance | 5.10.6 — Session configuration and persistence |

C1a migrated all 60 pre-existing C++ test sources (1,406 legacy
assert calls), unified local checks and added two CTest entries.
The maintainer confirmed all local tests passed; the six-configuration
CI run completed successfully. Full local transcript was not supplied.
The library's Release semantics and numerical thresholds were preserved.

C1b introduces optional private diagnostic flags, compile/link feature
detection, separate Linux ASan+UBSan and TSan CI jobs, offline signal
and error metrics, a deterministic C++ allocation/deallocation probe
for prepared Engine and routed ExecutionDomain processing, and optional
RTSan positive/negative probes. The replacement allocation probe runs
only in unsanitized UNIX builds; RTSan needs a compatible Clang/runtime.
No new DSP semantics or public API. Fuzz targets and broader numerical
and allocation coverage are future work. Expected normal CTest counts:
67 macOS / 73 ALSA Linux, with Python, Node.js, examples and daemon.
ASan/UBSan and TSan are not real-time deadline or hardware validation.
The maintainer confirmed all requested macOS tests passed; the eight-job
CI completed successfully (47881447721). Full local transcript was not
supplied. Optional RTSan was not separately validated.

C2 retains native MIDI timestamps and one processing-clock snapshot per
packet; serialized packet messages floor decreasing mapped frames at
the queue watermark, including genuine converted native-time regressions.
Count accepted adjustments, maximum adjustment, native-time regressions,
and busy/closed callback rejection separately. Strict timed submission
and ALSA receipt-time policy remain unchanged. CoreAudio publishes one
processing-entry anchor per valid nonzero rendering request, preserving
it through split blocks and forwarding boundaries through decorators.
Event draining still uses each subblock's actual DSP position. Native
CoreAudio host timestamps remain diagnostic presentation/render times,
not processing-entry anchors. Deterministic regression tests extend
existing MIDI and clock targets. The maintainer confirmed the requested
local tests/checks and physical MIDI trial passed. Full counters and
transcript were not supplied; CI 47903001969 completed successfully. Physical latency measurements and Linux acceptance remain open.

C3 checks public graph/FIFO adapter bus counts, frame bounds, pointer
metadata, channel counts and stride before processing, rejecting invalid
nonzero requests with quiescent diagnostic counters and silence in valid
available output prefixes. Core oversized calls are no-ops; internal Node
preconditions remain. Graph node outputs clear only the processed prefix.
Invalid event timing sequences are discarded at graph boundaries and counted;
equal offsets retain order. Daemon output protection defaults on, replaces
nonfinite samples with zero and clips finite samples outside [-1,1].
Raw metering precedes protection; nonfinite samples remain an unhealthy
exit condition. --output-protection=off bypasses sample modification.
New regressions cover graph/FIFO boundaries, active-prefix preservation,
invalid event timing, and protection. Expected normal CTest counts:
70 macOS / 76 ALSA Linux with optional dependencies available. No actual
memory extent validation is possible for caller-owned views. The initial
C3 build failed in test_input_block_dispatch due to the new generic
namespace detail; 3f0f66b isolates the helper in audio_buffer_detail.
The maintainer confirmed the corrected local tests passed. CI 47906863537
for the fix completed successfully; original C3 CI failed during build.

C4 separates daemon CLI options, runtime hosting, control routing, JSON
helpers, transport, and deterministic self-tests. Shared synthesis graph
recipes and application metering/control helpers reside in apps/common/
synthesis; existing examples forward to them. grafited has no examples
include dependency. The internal transport uses eight bounded nonblocking
slots, rotating service order, at most four admissions and one bounded
read/write per slot per poll. All route handlers still execute on the
single service owner. On accepted shutdown, stop admission and discard
incomplete requests; drain prepared responses within existing deadlines.
HTTP API v1 and browser assets remain unchanged. Extended Python test
covers slow-peer isolation, fragmented requests, request limit and
shutdown with partial peers. The maintainer confirmed the requested local
tests and checks passed; full transcript not supplied. CI 47908842628 was
queued at initial C5 verification. No new CTest entry; counts unchanged.

C5 renames development tools from develop/ to tools/, removes the write
probe and comment-only source/header placeholders and redundant empty
scaffolding, retains compatibility forwarding headers, and preserves
untracked legacy output via the ignore rule. The portable header-only
core is installable as grafite::core via find_package(grafite CONFIG).
Native SDK-dependent targets and the daemon remain source-build only.
Standalone defaults remain; embedded builds disable optional targets and
install by default. Exact-version package configuration is relocatable
with relative install destinations. Two external CTest consumers validate
relocated installation and add_subdirectory, including actual gain/event
processing and dependency propagation. 44 simple CTest declarations use
a shared helper without renaming targets. Expected normal counts:
72 macOS / 78 ALSA Linux with optional dependencies available.
The Python runner has a fourth unit test for its new default output path.
C5 has not yet been compiled or accepted by the maintainer. Historical
checkpoint text is archived verbatim; active documentation is updated.

The developer confirmed local software tests for 5.10.5b–e and
successful browser audio with CoreAudio after 5.10.5f. The full local
5.10.5f regression transcript was not separately supplied. Historical
pre-C1 Release assert-based results had incomplete coverage.

See [assessment](reviews/2026-12-07-ASSESSMENT.md),
[roadmap](ROADMAP.md) and architecture sections 6.15–6.20. C4 CI and C5 acceptance
remain open; the original review documents and experimental probes
are not committed. Multicore DSP is an explicit later milestone.

Current native limitations remain: final Linux MIDI/daemon acceptance, direct
PCM and independent hardware clock tests, measured latency and tuning.
Software-only work can proceed; explicitly record hardware deferrals.

## Historical evidence

The complete earlier checkpoint text is preserved in
[history/STATUS-through-2026-12-07.md](history/STATUS-through-2026-12-07.md).
This checkpoint and ROADMAP.md take precedence over historical entries.
