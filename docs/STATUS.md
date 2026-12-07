# Development checkpoint

Updated: 2026-12-07.

## Current checkpoint — start here

| Item | Value |
| --- | --- |
| Repository | grafite-audio/grafite |
| Active branch | develop |
| Latest locally validated software checkpoint | 3f0f66b64d306ca8d850bd401dee16d48b7c7740 |
| Latest validated CI | 47903001969, success (C2) |
| main (unchanged) | d4666f441a8c235465ce928daa8dfb5cb454f3be |
| 5.10.5a–f | Complete at recorded software/functional scope |
| 5.10.C1a | Local software and six-configuration CI passed |
| 5.10.C1b | Local macOS and eight-configuration CI passed |
| 5.10.C2 | Local tests, physical MIDI and CI passed |
| 5.10.C3 | Local tests passed after namespace correction; corrected CI pending |
| 5.10.C4 | Implementation candidate; local and CI validation pending |
| Next after C4 acceptance | 5.10.C5 — Repository and packaging consolidation |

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
for the fix was queued at verification; original C3 CI failed during build.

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
shutdown with partial peers. Native compilation and full integration
validation remain pending. No new CTest entry; expected counts unchanged.

The developer confirmed local software tests for 5.10.5b–e and
successful browser audio with CoreAudio after 5.10.5f. The full local
5.10.5f regression transcript was not separately supplied. Historical
pre-C1 Release assert-based results had incomplete coverage.

See [assessment](reviews/2026-12-07-ASSESSMENT.md),
[roadmap](ROADMAP.md) and architecture section 6.15. C3 corrected CI and C4–C5 acceptance
remain open; the original review documents and experimental probes
are not committed. Multicore DSP is an explicit later milestone.

Current native limitations remain: final Linux MIDI/daemon acceptance, direct
PCM and independent hardware clock tests, measured latency and tuning.
Software-only work can proceed; explicitly record hardware deferrals.

The sections below preserve historical evidence. For the next
increment and current priorities, this checkpoint and ROADMAP.md
take precedence over older entries.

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
| Acoustic listening check | Passed on 2026-11-28 with configurable-gain example; qualitative developer report |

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
and qualitative acoustic listening tests. Milestone 5.5 is complete
for the experimental configuration tested.

## Repository migration (2026-11-28)

Transferred the existing repository to the GRAFITE Audio organization.
GitHub repository ID 1399689099, develop HEAD
68d7d240f2bca52f499ca86ce75108ecdd7846bf and main HEAD
71250e74e4a3162b849369b5da26656d22a3910e matched their pre-transfer
values. The previous CI run remains accessible at the new URL.
The developer updated the local origin and confirmed successful fetch
and branch synchronization. The remote was switched from HTTPS to SSH
for authenticated pushes. Tracked .DS_Store was removed in bd692e3;
the existing ignore rule was retained. GitHub integration is authorized
for the new organization. The runtime baseline above is unchanged.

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

## Acoustic validation and milestone closure (2026-11-28)

A repeat 30-second adaptive connected loopback on the existing runtime
reported zero capture errors, invalid output callbacks, dropped frames,
overflows, playback underflows and recovery events. The domain and
final output counters both reached 1,323,706 frames. FIFO mean/stddev
were 4947.943/230.651 frames. No loopback was audible at the original
0.02 gain. The separate sine output was reported audible and the
capture example returned 239,616 frames, RMS 0.00916236 and peak
0.0835856.

Diagnostic code commit [0c6f7f3](https://github.com/grafite-audio/grafite/commit/0c6f7f3b28b7042543f36c673ce8261b610b6963)
added --gain (0..1, default 0.02) to both loopback modes and an
example-local OutputLevelProcessor with RMS, peak, finite sample
count and nonfinite sample count. It also extended the existing
domain adapter test. The portable core and native backends are unchanged.

The developer subsequently confirmed that the loopback works and
that their own voice is clearly audible, with a small perceptible
delay. This closes the qualitative listening check. The exact gain,
new output statistics and detailed CTest output for this diagnostic
commit were not supplied; do not infer them from the earlier run.

The nominal FIFO target of 4800 frames at 48 kHz corresponds to
100 ms of buffering, consistent with the reported delay. This is
not an end-to-end latency measurement. The connected graphs execute
within the same block without an extra block delay per connection.
Latency tuning and instrumentation remain future work.

For repeat listening checks, use headphones at moderate volume:

```sh
./build/grafite_coreaudio_engine_loopback \
    --multigraph --drift --duration 30 --gain 0.5
```

## Current priority: native ALSA

Milestone 5.5 is closed for the tested experimental configuration.

### 5.6.1 PCM configuration (validated 2026-11-28)

Code commit 49a144709d064f8fd9f1311c7d0ba7253a0b1fc9.
The developer confirmed all 30 Debug CTest tests passed on Linux Mint
20.3 (Ubuntu focal), GCC 10.5, CMake 3.16.3 and ALSA 1.2.2.
GCC 9.4 lacks the required std::span header; selecting g++-10 in
a separate build directory resolved compilation. CTest 3.16 requires
running from the build directory (a subshell preserves the caller's cwd).

PCM discovery returned the HDA Intel PCH / ALC3253 analog codec and
HDMI/plugin endpoints. The default PCM routes through PulseAudio.
Playback and capture both accepted the requested native-endian Float32,
48 kHz, interleaved access, 512-frame period and 2048-frame buffer,
with two playback channels and one capture channel. Direct hardware
PCM configuration has not been tested. Hints do not guarantee direction
or capabilities. No audio was transferred by the probe.

### 5.6.2 Native playback (validated 2026-11-28)

AlsaPlayback owns a finite, precomputed interleaved Float32 buffer,
runs one nonblocking PCM transfer worker, handles short writes and
EAGAIN, and attempts XRUN recovery via prepare. The control thread
joins on completion or requests cancellation and discards queued audio.
Finite transfer and drain retries have no-progress timeouts; individual
ALSA/plugin calls do not have a guaranteed application-controlled bound.
Suspend/disconnect are terminal errors in this increment. Written frames
count accepted transfers, not physical acoustic delivery; an XRUN can
discard pending frames. No AudioProcessor or DSP integration yet.

Code commit 8abebe2a8552f233d6893643c1d4ff437f5d5809.
The developer confirmed a successful Linux build, all 31 CTest tests
passed, and the 440 Hz sine was clearly audible. Detailed hardware
transfer counters were not supplied. S16 streaming remains pending.

### 5.6.3 AudioProcessor playback (validated 2026-11-28)

AlsaPlayback now also accepts a borrowed output-only AudioProcessor,
a maximum block size and a finite frame count. It reuses the PCM
worker, preallocates planar and interleaved block buffers, renders
at most min(period, DSP maximum) frames, and keeps unwritten samples
across short writes and EAGAIN. It records processed and accepted
frames separately; cancellation can leave one rendered block partly
unwritten, and XRUNs can discard already accepted frames. The original
finite-buffer path is preserved. No core DSP or CoreAudio changes.

The new grafite_alsa_engine_sine example runs either Engine or a
connected two-graph ExecutionDomain and reports level and timeline.
Code commit 5aee6e8508441569f8aab49c56860ea552bc5dcd.
The developer confirmed compilation, all 33 CTest tests and both
hardware listening checks passed on Linux Mint. Detailed transfer
and level counters were not supplied.

### 5.6.4 Native capture (validated 2026-11-28)

AlsaCapture delivers finite Float32 PCM capture to a borrowed
AudioInputSink on its worker thread. The existing CoreAudio sink
interface was extracted unchanged into a portable header so both
backends use the same planar input contract. Capture preallocates
interleaved and planar buffers, reads bounded blocks, delivers only
valid samples, handles partial reads and attempts XRUN recovery via
prepare/start. Cancellation drops unread PCM data; successful reads
are delivered exactly once. XRUNs may lose source frames and counts
do not establish physical timeline continuity. Suspend/disconnect
remain terminal; ALSA calls have no hard bounded-latency guarantee.

Code commit 97ef35e123dc96e2539a204372d41cb9665cdd89.
All 34 Linux tests passed. A 30-second capture on default delivered
1,440,000 frames, with 5907 read calls, 1427 partial reads and zero
XRUNs, recoveries, errors and nonfinite samples, but RMS/peak zero.
The microphone level was zero. After increasing it, the 5-second
test delivered all 240,000 frames (1017 reads, 338 partial reads,
zero timeouts, XRUNs, recoveries, errors and nonfinite samples).
RMS 0.344565, peak 1.01384; reduce input gain for headroom.
arecord/aplay with default worked; both arecord and GRAFITE failed
to open plughw:CARD=PCH,DEV=0 with device busy. PulseAudio ownership
is a likely explanation, not independently established. Direct
hardware access is not validated. macOS regression remains a CI target.

### 5.6.5 Full-duplex loopback (validated 2026-11-28)

The new ALSA example composes existing capture and playback workers
with the portable SPSC FIFO, fixed-ratio SRC/channel routing,
RingBufferEngineProcessor and either Engine or the existing four-graph
diamond ExecutionDomain. Both endpoints request 48 kHz Float32;
mono input is duplicated to stereo. The control thread primes the
FIFO before starting playback, with a five-second startup timeout.
Capture is cancelled after finite playback drains. Default gain 0.1,
FIFO startup 9600 frames, capacity 48000. The conservative startup
buffer is intentional for the first PulseAudio-backed test, not a
latency target. No adaptive drift correction or new DSP core changes.
Independent clocks can still drift at identical nominal rates.

Build and run all 34 tests. With headphones at low volume, run
grafite_alsa_engine_loopback --duration 10 --gain 0.1 and repeat
with --multigraph. Check listening, nonzero RMS/peak, zero XRUNs,
errors, dropped/underflow and nonfinite samples, and exact DSP/output
frame accounting. Capture cancellation is expected. Null PCM is not
a paced duplex device, so the concurrent example is a manual hardware
test, not a new null CTest. Existing portable FIFO/adapter tests and
individual PCM tests remain the automated coverage. Next: adaptive
drift/clock validation only after these runs. S16 and indefinite
streaming remain pending.

First 10-second monograph run on default (developer report):
480,000 requested/processed/written/timeline frames, 489,883 captured
and delivered, zero capture/playback XRUNs and PCM/cleanup errors,
zero FIFO drops, overflows, underflows and recoveries. FIFO initial
9831, final 9882, peak observed 9831 frames. Output RMS 3.94324e-05,
peak 0.000184542, 960,000 finite samples. No audible loopback reported.
The structural run was successful but acoustic validation was initially open.
The example now also measures raw capture and routed pre-DSP levels;
read all three meters after both workers join. Check PulseAudio
recording stream/source and gain while duplex is active, and compare
standalone capture without changing microphone settings. No transfer,
gain, FIFO, resampling or core changes in this diagnostic increment.
The raw capture meter includes priming/tail; pre-DSP and output meters
cover the same processed frames.

After reboot the microphone returned usable levels (standalone RMS
0.101042, peak 0.498932). Developer confirmed good acoustic loopback
on speakers and headphones. The 30-second four-graph run on default
(commit 4f6c786c0dc3bab502c59a0e418755f5bee3d5d7) delivered 1,450,360
capture frames, 1,440,000 processed/written/timeline frames, no XRUNs,
errors, FIFO drops/underflows/recoveries or nonfinite samples.
FIFO initial 10032, final 10359 frames; initial/final difference
includes startup/drain and is not a clock drift measurement.
Input RMS/peak 0.148169/1; pre-DSP 0.1487/1; output 0.01487/0.1,
matching configured gain 0.1. Physical microphone failure cause
remains unestablished; direct hardware access remains untested.

### 5.6.6 Drift adaptation and monitoring (validated on default PCM 2026-11-28)

The ALSA example accepts --drift, --monitor and --window (seconds).
It reuses the same proportional controller settings as CoreAudio
(+/-300 ppm, 0.1 ppm/frame, 0.25 s smoothing, nominal ratio 1).
Keep the 9600-frame target/startup and 48000-frame FIFO capacity for
the first comparison. Control-thread sampling at approximately 50 Hz
uses actual elapsed times, skips the first 5 s and excludes drain
using an atomic AlsaPlayback transfer_finished flag. Window means,
sample standard deviations, extrema and window-mean slope are
reported. The slope is a residual FIFO trend, not a direct oscillator
measurement. Correction is SRC control effort, not measured hardware
clock drift. Capture/playback can share PulseAudio clocking, so this
test does not establish independent physical-clock support.
Existing tests cover the controller; playback tests now also check
transfer-phase completion. Expect 34 tests on Linux. No core changes.

Code commit 93002f5925d0d426e18a48a99dd0134e200b846c.
CI run 46157812180 completed successfully. Developer supplied the
final diagnostics of two 600-second multigraph runs on Linux Mint
using default PCM (PulseAudio), with 30-second statistical windows,
48 kHz on both endpoints, gain 0.1 and the same FIFO configuration.

| Metric | Fixed SRC | Adaptive SRC |
| --- | ---: | ---: |
| Monitoring samples (after 5 s) | 29750 | 29749 |
| FIFO mean (frames) | 7151.879 | 8762.328 |
| FIFO stddev (frames) | 258.429 | 538.294 |
| FIFO min/max (frames) | 6391 / 7935 | 6919 / 9932 |
| FIFO trend (frames/s) | -0.009 | 2.560 |
| Residual FIFO trend (ppm) | -0.188 | 53.330 |
| SRC correction mean (ppm) | 0 | -60.398 |
| SRC correction stddev (ppm) | 0 | 47.012 |
| SRC correction min/max (ppm) | 0 / 0 | -187.651 / 2.219 |
| Final SRC correction (ppm) | 0 | -7.169 |
| Captured/delivered frames | 28810192 | 28810440 |
| Processed/written/timeline frames | 28800000 | 28800000 |
| Final FIFO frames (after drain) | 10191 | 12205 |
| Pre-DSP RMS | 0.0561004 | 0.0686146 |
| Output RMS | 0.00561004 | 0.00686146 |

Both runs: zero XRUNs, recovery events, FIFO drops/overflows/underflows,
PCM/cleanup errors and nonfinite samples. Playback drained normally;
capture cancellation expected. Both had 57,600,000 finite pre-DSP
and output samples and the expected 0.1 RMS gain. Input/pre-DSP peaks
reached 1, so microphone headroom deserves attention. Full local CTest
output and explicit long-run listening feedback were not supplied;
CI passed and the previous 5.6.5 acoustic tests were confirmed.

The fixed SRC baseline was essentially stationary. The adaptive SRC
returned the FIFO toward its 9600-frame target (last window mean
9236.789, stddev 263.870 frames, correction mean -11.269 ppm).
The positive residual trend and larger full-run variance include
the controller's settling transient, not evidence of instability.
Keep drift opt-in; its necessity on this PulseAudio configuration
has not been demonstrated. No claim of independent physical-clock
validation or measured acoustic latency is made.

Next: 5.6.7 review the common backend contract and distinguish shared
configuration/lifecycle semantics from backend-specific mechanics.
Preserve existing APIs and regression coverage. Make FIFO and PCM
buffer tuning an explicit follow-up, using controlled measurements.
Direct hardware access, independent devices, unequal-rate ALSA
validation, S16/indefinite streaming and latency measurement remain
open; they are not prerequisites for this experimental checkpoint.

### 5.6.7a Common client stream description (validated 2026-11-28)

Add portable io::AudioStreamSpec and stream_spec() accessors to both
CoreAudio endpoints, both ALSA endpoints and the offline file backend.
Keep existing constructors, PCM config, lifecycle, diagnostics and
transfer algorithms unchanged. CoreAudio stores the validated client
configuration; ALSA reports the applied PCM rate and channel count
and effective processing/transfer block cap. The block limit is not a
hardware period or a latency measurement. Both native loopback examples
print the description. Add structural validity tests and ALSA accessor
assertions. Expected CTest totals: 35 on Linux with ALSA and examples,
30 on macOS. Run short hardware loopback regressions on both platforms.
No common virtual lifecycle abstraction or source relocation in this
increment.

Code commit 8044eb5ec52671ca20c281b6c4a9a7b239a27190.
CI run 46160948774 passed. Developer confirmed build and all local
CTest tests passed on Linux Mint and macOS (full CTest logs not
supplied). Both 30-second adaptive multigraph regression runs
completed without PCM/render errors, XRUNs where reported, FIFO
drops/underflows/recoveries or nonfinite samples. Linux processed,
wrote and advanced exactly 1,440,000 frames; FIFO mean/stddev
7627.349/264.321, mean correction -175.232 ppm, output RMS 0.0139489
from pre-DSP RMS 0.139489 at gain 0.1. macOS final output requests
and domain timeline both 1,323,706 frames, FIFO mean/stddev
4980.574/212.182, correction mean +29.426 ppm, max capture/output
callback gaps 10.667/10.674 ms, output RMS/peak 0.001218681/0.02214151.
The earlier running output snapshot was 1,323,236 frames, distinct
from the final count. These are numeric regressions; separate
listening feedback for these runs was not supplied.

### 5.6.7b Public backend headers and lifecycle review (validated 2026-11-28)

Canonical concrete backend headers now live under
include/grafite/backend/{coreaudio,alsa,file}. The six old headers
are compatibility forwarders. Native ALSA source files and the
native loopback examples use canonical includes; WAV gain helper
uses the new file backend path. Existing namespaces, constructors,
CMake targets and platform gating are unchanged; old ALSA include
directory remains available. No lifecycle, PCM transfer or DSP
algorithm changes. Architecture section 5.7.1 documents current
start/stop/wait and diagnostic access semantics; no shared virtual
base or premature state machine. Existing native examples/tests
exercise old and new include paths. Expected CTest totals unchanged
(35 Linux with ALSA, 30 macOS).

Code commit 951210d8006a68b85b65ccb270eca731cadbc493.
CI run 46163394635 completed successfully. Developer supplied final
diagnostics of 30-second adaptive multigraph regression runs on
macOS and Linux Mint. No render/PCM errors, FIFO drops/overflows/
underflows/recoveries or nonfinite samples were reported on either
platform. Linux also reported zero capture/playback XRUNs and
successful drain; capture cancellation was expected.

| Metric | macOS CoreAudio | Linux ALSA default |
| --- | ---: | ---: |
| Monitoring samples (after 5 s) | 1250 | 1249 |
| FIFO mean (frames) | 5011.882 | 7762.283 |
| FIFO stddev (frames) | 186.848 | 254.349 |
| FIFO min/max (frames) | 4565 / 5112 | 7059 / 8390 |
| FIFO trend (frames/s) | -0.143 | 5.770 |
| SRC correction mean (ppm) | +29.426 | -162.203 |
| SRC correction stddev (ppm) | 1.021 | 7.265 |
| Final SRC correction (ppm) | +25.553 | -145.047 |
| Captured frames | 1441280 | 1450552 |
| Final output/domain timeline (frames) | 1323706 | 1440000 |
| Finite output samples | 2647412 | 2880000 |
| Output RMS | 6.618444e-05 | 0.0151613 |
| Output peak | 8.882568e-04 | 0.1 |

Linux requested/processed/written/timeline counts all equal 1,440,000.
Pre-DSP RMS 0.151613, consistent with the measured output gain 0.1.
Raw input peak 1; input headroom remains worth checking. CoreAudio
running output snapshot 1,322,765 frames differs from final output
requests, which exactly match the domain timeline. Maximum capture/
output callback gaps 10.667/10.675 ms. Mac output RMS was low relative
to the previous test; input stimulus was not controlled or documented.
No new audio-level defect is established. These are successful
numerical hardware regressions, not controlled acoustic latency
measurements. Separate local CTest logs and listening confirmation
for this increment were not supplied; CI passed. No source changes
are needed to close this structural checkpoint.

Next: 5.6.7c configurable endpoint, FIFO and PCM settings, followed
by 5.6.7d controlled buffer tuning and latency characterization.
Preserve existing defaults and test each increment on both platforms.
Indefinite ALSA streaming, install/export targets and independent
physical clock validation remain open.

### 5.6.7c.1 Configurable loopback settings (implemented; validation pending)

Developer subsequently confirmed Linux tests passed for 5.6.7b.
The examples share an example-local LoopbackConfig parser/validator.
New options on both platforms: --input-rate, --output-rate (integer
Hz), --block-size (maximum client processing block), --fifo-target
(start/recovery threshold and adaptive controller target), and
--fifo-capacity (both FIFO quantities in input frames). ALSA also
accepts --pcm-period and --pcm-buffer, common requested frame sizes
for both endpoints; actual negotiated sizes are reported separately.
Existing defaults remain: 48k/44.1k on macOS, 48k/48k on Linux, block
512, FIFO capacity 48000, target 4800/9600 respectively, ALSA period
512 and buffer 2048. Drift remains opt-in.

Example limits: rates 8000..192000 Hz, block 1..8192, target/capacity
2..1920000 frames, at least one block free above target, target at
most four input seconds, supported SRC ratio including adaptive margin.
ALSA period 1..8192 and buffer 2..65536 with buffer > period.
These limits are CLI safeguards, not device capability guarantees.
The ALSA finite capture target uses input rate and duration plus 10 s;
playback and DSP timeline use output rate. FIFO statistics use input
rate. The CoreAudio block limit does not set the OS hardware period.
No transfer-loop, DSP, lifecycle or public library API changes.
The CLI validator has a new portable CTest. Expected totals:
31 macOS, 36 Linux with ALSA and examples.

Validate defaults first, then change one variable at a time: e.g.
macOS --fifo-target 2400 with all other defaults; separately try
--block-size 256 with original FIFO target. Verify counters, frame
accounting and listening, keeping headphones at low volume. Linux
also needs unequal-rate and PCM settings tests on supported devices.
Lower targets may cause underflow; no latency guarantee is implied.
General device selection on CoreAudio, multichannel configuration,
indefinite ALSA streaming and structured application config remain
separate future work.

macOS results for code commit cfc766bf71154b0da61e81c58eb64ed4b2682551
(CI run 46264860343 passed):
- A, defaults: captured 1441280, final domain/output 1323706,
  FIFO mean/stddev 5024.358/175.773, mean correction +29.426 ppm.
- B, FIFO target 2400: same frame accounting, FIFO mean/stddev
  2105.608/175.192, mean correction +14.719 ppm.
  A/B: zero render errors, FIFO drops/overflow/underflow/recovery,
  invalid output callbacks and nonfinite output samples.
- C, block size 256, default FIFO target: 2815 capture callbacks,
  2815 render errors, zero captured frames and zero output level.
  Domain/output timeline still matched; startup silence is not
  counted as an underflow, so the former example could report success.
  Static review found that AUHAL input was rendered in artificial
  subrequests instead of rendering the native callback slice once.
  Native OSStatus was not recorded; the precise original error is
  unknown. Linux hardware is temporarily unavailable.

### 5.6.7c.2 CoreAudio capture slice handling (macOS hardware validated)

Use one AudioUnitRender per native input callback with its complete
frame count and original timestamp (AUHAL input bus 1). Query
MaximumFramesPerSlice after initialization and allocate the native
render buffer on the control thread, independently of DSP block cap.
Reject oversized callbacks instead of allocating or truncating.
Dispatch successfully rendered data to AudioInputSink as bounded
zero-copy planar subviews. Add portable dispatch tests (512/256,
partial final blocks, multichannel stride, zero frames). Retain last
nonzero OSStatus and print native render capacity/final diagnostics.
The example fails on capture failure, invalid callbacks, FIFO
transfer errors and timeline/sample accounting mismatch. Silence
alone is not an error. No changes to ALSA transfer or DSP algorithms.
See Apple TN2091 and QA1533. Dynamic device changes remain unsupported.
Expected test counts: 32 macOS, 37 Linux with ALSA and examples.
Code commit 56872ab0ed7041969a24688be52edf92a69c4264.
CI run 46266164420 completed successfully. Developer supplied three
30-second adaptive multigraph macOS runs on 2026-11-29. Test C
(block 256) now captures successfully, resolving the earlier failure.
Tests A and B repeated after the fix also pass numerically.

| Metric | A | B | C |
| --- | ---: | ---: | ---: |
| DSP block cap | 512 | 512 | 256 |
| FIFO target (input frames) | 4800 | 2400 | 4800 |
| FIFO mean (frames) | 5035.732 | 2086.536 | 5073.268 |
| FIFO stddev (frames) | 161.272 | 153.365 | 119.867 |
| FIFO min/max (frames) | 4565 / 5112 | 2026 / 2556 | 4582 / 5115 |
| FIFO trend (frames/s) | 0.628 | -1.495 | -0.220 |
| SRC correction mean (ppm) | +29.426 | +14.719 | +17.594 |
| Final SRC correction (ppm) | +25.553 | +7.526 | +14.409 |
| Final captured frames | 1441280 | 1441280 | 1441280 |
| Final output/domain timeline | 1323706 | 1323706 | 1323706 |
| Output RMS | 2.584182e-04 | 2.469675e-04 | 3.598341e-04 |
| Output peak | 2.973354e-03 | 2.027493e-03 | 2.620937e-03 |

All runs: 2815 capture callbacks, zero final render errors and last
render status zero, zero invalid output callbacks, dropped frames,
FIFO over/underflows/recoveries and nonfinite samples. Final output
sample count 2647412 in each run, twice the final timeline.
Maximum callback gaps 10.667/10.674 ms on capture/output in all
three runs. Output levels are low; no controlled stimulus or separate
listening confirmation was supplied. Full local CTest output for
this increment was not supplied; CI passed. Linux hardware checks
for c.1/c.2 remain deferred. No independent-clock or physical
latency claims follow from these runs.

Next: 5.6.7d. Begin macOS FIFO target sweep with block cap 512,
48k/44.1k client rates, capacity 48000, gain 0.1 and drift enabled.
Test target 1200, then 960, 720 and 480 only if prior runs are
clean. Stop reducing when underflow, recovery or other transfer
errors occur. Repeat near-boundary tests and run long-duration
validation at a conservative working target. Measured FIFO occupancy
in milliseconds is a buffering proxy, not end-to-end latency.
Keep defaults unchanged. Linux CLI/hardware and independent clock
validation remain open; no new code is required for the initial sweep.

### 5.6.7d.1 Initial FIFO sweep and file-based benchmark runner

Developer ran a local shell sweep on code commit 56872ab, macOS,
30 s per target, adaptive, block 512, default capacity/rates and
gain 0.1. D (target 1200): FIFO mean/stddev 1530.018/169.597,
min/max 1421/2027, mean correction +78.026 ppm, final +67.104 ppm,
captured 1441280, final domain/output 1323706, zero errors,
underflows/recoveries or dropped frames, exit 0.
E (target 960): FIFO mean/stddev 828.430/247.067, min/max 503/1023,
mean correction +5.877 ppm, final correction 0, final captured
1440256, remaining FIFO 0, one underflow event (8 frames),
no recovery, no capture/render/overflow/nonfinite errors, exit 1.
F/G not run due to fail-fast. The error may have occurred during
shutdown: input currently stops before output, and final capture
count was lower than in D. No per-event timestamp establishes when
the underflow occurred. Do not treat 960 as an established steady
state stability threshold.

Add develop/loopback_sweep.py (Python standard library) for both
backends: unique report directory, complete logs and compact
summary.txt, metadata and exact commands, fail-fast, repetitions,
nonzero overall status. Terminal prints only report location.
No runtime changes. Runner unit tests initially failed on macOS with
Python 3.14.7: the mock of subprocess.run also intercepted the uname
subprocess used by platform.platform(). Isolate native execution in
run_loopback() and mock that function only, retaining real host metadata.
No change to the native command, report format or audio runtime.
Developer confirmed all three Python tests passed on macOS after
commit 21a8095. No hardware run of the Python runner supplied yet.
Linux hardware remains deferred. No changes to default buffering.

### 5.6.7d.2 CoreAudio shutdown ordering (validated on macOS 2026-11-29)

Stop playback before capture in the engine loopback example. Keep the
producer active while stopping the consumer, preventing starvation
caused solely by deliberately stopping capture first. Snapshot FIFO
and cumulative error counters before stop; report final totals and
shutdown deltas for underflow events/frames, recovery, drops, overflow,
capture render errors and invalid output callbacks. Report occupancy
after output stop and after both stops. Running snapshots are independent
atomic reads, not a simultaneous boundary or precise event timestamps;
shutdown deltas include the interval from each snapshot to quiescence.
Do not ignore shutdown errors: final counters still determine pass/fail.
Always print final DSP/output timeline even when validation fails.
Extend the file-based benchmark summary and existing mocked runner test
to retain the new fields. No backend class, DSP, ALSA or default changes.
Expected CTest counts unchanged (32 macOS, 37 Linux with ALSA);
three Python tests. Developer confirmed local compilation and tests
passed. CI run 46312392678 completed successfully for code commit
9dc6cb0f2aed2a0f5c8bc8e21344db98a8c38e31.

The first file-based sweep (UTC 2026-11-29 21:39:07) completed six
of six 30-second adaptive multigraph runs successfully. Client
rates 48000/44100, DSP block cap 512, native capture render capacity
512, FIFO capacity 48000, gain 0.1. All six: zero running/shutdown
underflows, recoveries, dropped frames, overflow, capture errors,
invalid output callbacks and nonfinite samples. Final output and
domain timeline both 1322765 frames, output sample count 2645530.
FIFO target 960 now passes all three repetitions; this supports,
but does not prove, the earlier shutdown-starvation hypothesis.

### 5.6.7d.3 Short-duration FIFO boundary sweep (validated on macOS)

Second sweep (UTC 2026-11-29 21:56:16), same code and settings:
three runs at target 720 passed, first run at 480 failed, remaining
two not attempted because fail-fast worked. All four runs had
matching final domain/output frame counts (1322765), zero capture
errors, drops, overflow, invalid output callbacks and nonfinite
samples. Target 480 had 53 underflow events, 53 missing output
frames and 53 recoveries, all in the running interval, zero shutdown
deltas. The FIFO reached zero; this is a genuine streaming failure
in the tested configuration, not a shutdown artifact.

| Target (input frames) | Repeat | FIFO mean | FIFO stddev | FIFO min/max | SRC mean ppm | Result |
| ---: | ---: | ---: | ---: | ---: | ---: | --- |
| 1200 | 1 | 1468.982 | 134.969 | 978 / 1527 | 30.869 | pass |
| 1200 | 2 | 1318.131 | 246.986 | 978 / 1528 | 30.892 | pass |
| 1200 | 3 | 1278.391 | 253.604 | 979 / 1528 | 30.892 | pass |
| 960 | 1 | 827.698 | 247.308 | 503 / 1023 | 5.877 | pass |
| 960 | 2 | 777.779 | 254.935 | 503 / 1023 | 5.877 | pass |
| 960 | 3 | 775.656 | 254.646 | 503 / 1023 | 5.877 | pass |
| 720 | 1 | 1394.224 | 180.871 | 915 / 1516 | 75.078 | pass |
| 720 | 2 | 831.705 | 240.084 | 471 / 1017 | 27.983 | pass |
| 720 | 3 | 793.030 | 250.110 | 471 / 1017 | 27.983 | pass |
| 480 | 1 | 283.486 | 253.165 | 0 / 512 | 3.087 | fail |

Mean of run means at 1200/960/720: 1355.168/793.711/1006.320
input frames (28.23/16.54/20.97 ms). Failed 480 run mean 5.91 ms.
Reducing target did not monotonically reduce measured occupancy.
Native callback cadence approximately 10.67 ms; startup phase and
slow controller convergence may explain variability. Monitoring
min/max are sampled observations, not exact extrema. Controller
correction is not a direct measurement of physical oscillator drift.
No universal minimum latency or device-independent stability claim.
Output levels were low and stimulus uncontrolled; acoustic validation
at these targets remains open.

### 5.6.7d.4 Long-duration FIFO validation (macOS, 2026-11-30)

The developer supplied the file-based sweep summary and complete log
(UTC 2026-11-30 20:12:45). Git checkout 6a80a33ab7a0aa08ccbbd68ff7b4d238b70d64bc
was clean; the runner does not independently verify executable provenance.
The preceding runtime code commit is 9dc6cb0. One 600-second adaptive
four-graph CoreAudio loopback passed at FIFO target 960 input frames
(20 ms nominal), capacity 48000, client rates 48000/44100, DSP block
cap 512, native capture render capacity 512, gain 0.1 and 30 s windows.

| Metric | Result |
| --- | ---: |
| FIFO mean / stddev (frames) | 1027.079 / 258.102 |
| Sampled FIFO min / max (frames) | 480 / 1522 |
| FIFO trend (frames/s) | -0.797 |
| Running / post-output-stop / final FIFO (frames) | 993 / 993 / 993 |
| SRC correction mean / stddev (ppm) | +18.534 / 14.399 |
| SRC correction min / max (ppm) | +3.220 / +56.221 |
| Final SRC correction (ppm) | +3.220 |
| Capture / output callbacks | 56253 / 56250 |
| Final captured frames | 28801536 |
| Final domain / requested output frames | 26460000 / 26460000 |
| Output level samples | 52920000 |
| Output RMS / peak | 3.039950e-04 / 3.856371e-02 |
| Maximum capture / output callback gap (ms) | 10.667 / 10.676 |

All running and shutdown underflow, recovery, drop and overflow
counters were zero; capture render errors, invalid output callbacks
and nonfinite output samples were also zero. Exit status 0.

Window statistics expose a slow transient: mean FIFO occupancy
decreases from 1377.346 frames (5--30 s) to 873.623 (570--600 s),
with sampled minima 946 and 480 respectively. Window mean correction
decreases from +52.974 to +3.465 ppm. Instantaneous observations show
two recurrent occupancy levels separated by approximately 512 frames,
consistent with callback granularity. The decay is consistent with the
first-order approximation tau = 1/(48000 * 0.1 * 1e-6) = 208.3 s for
the existing bounded proportional controller (0.1 ppm/frame,
+/-300 ppm, occupancy smoothing 0.25 s). This is an interpretation
of the transient, not an independent physical clock measurement.
The controller samples occupancy before consumption on the consumer
thread, unlike the asynchronous monitor. The final FIFO snapshot
is not the steady-state mean. Asymptotic equilibrium and robustness
to independently clocked devices remain unverified.

Accept target 960 as an experimental working point for this specific
Mac/configuration, not as a universal default or a latency guarantee.
Keep current defaults and controller unchanged. The 720-frame target
has short-duration evidence only; a further long test is optional
rather than a prerequisite to development. Avoid further short sweeps
at 480 with the current native period. No acoustic stimulus or listening
check was supplied for this run; FIFO residence is not measured
end-to-end latency.

Next: hierarchical composition (see milestone 5.7 checkpoint below). Native
buffer configuration, physical latency measurement, independent
physical clock validation and Linux CLI/hardware regressions remain
open under 5.6.7. Milestone 5.6 is not formally closed. No runtime
or default changes in this documentation checkpoint.

## Completed portable-core milestone 5.7 (2026-11-30)

Reviewed Node, Graph, CompiledGraph, ProcessContext, EventBuffer,
Engine and ExecutionDomain on base 435f6fc. Graph is nonmovable;
compilation consumes nodes; internal event connections exist but
external graph event ports were absent. Adopt nested compiled
subgraphs as ordinary nodes, rather than flattening. See the contract
in ARCHITECTURE.md section 5.8. Group work into functional increments.

5.7.1 implements graph-level event declarations and typed connections,
external input storage, output binding to the producing event buffer,
and setup-resolved cached access. The const output view must be
refreshed after each block to observe the current size. New
graph_event_io CTest covers structure, duplicate/invalid endpoints,
external/internal source exclusivity, event order/offset/payload,
fan-out, output aliases, zero capacity, zero/variable blocks and
cached references after move. No Engine/ExecutionDomain or backend
changes. Expected CTest counts: 33 macOS, 38 Linux with ALSA and
examples. Developer confirmed all local tests passed; CI run
46512492620 completed successfully. The 30 s CoreAudio multigraph
regression on clean checkout cc820ce (UTC 2026-11-30 21:08:08)
passed at FIFO target 960, block cap 512, rates 48000/44100,
capacity 48000 and gain 0.1. All streaming/shutdown errors,
underflows/overflows, drops, recoveries and nonfinite samples zero;
domain/output 1322765 frames each. FIFO mean/stddev 1398.834/194.260,
sampled range 946--1522 frames; SRC mean/final +52.974/+49.858 ppm.
Consistent with the preceding long-run initial transient. Executable
provenance not independently verified. 5.7.1 validated on macOS.

5.7.2 implements CompositeNode in a standalone public core header.
An owned copyable factory constructs fresh graphs, the constructor
freezes the typed boundary schema, and prepare compiles and resolves
all bindings before replacing the previous prepared runtime.
The block path copies bounded audio/event sequences, executes the
child with the parent's absolute position, and copies outputs back.
No new scheduler, thread, Engine, domain, backend or external
dependency. The new composite_node CTest covers nested/flat
equivalence, independent instances, same-block events and audio,
variable/zero blocks, capacity, reset/reprepare, schema/factory/
compilation failures, move, silence and Engine/connected-domain
integration. Expected CTest counts 34 macOS and 39 Linux with ALSA
and examples; developer confirmed all local tests passed on macOS
for code commit addb9c9. CI run 46514414915 was in progress at the
start of the next increment. Independent allocation instrumentation
is pending; no claim of certification. Milestone 5.7 is locally
validated. No new hardware run was required for this increment.

## Current portable-core milestone 5.8 (2026-11-30)

5.8.1 implements qualified synchronous Engine/domain event access,
ScheduledEventQueue with bounded absolute-frame SPSC transfer,
EventIngress with setup-resolved per-port bindings and optional
integration with EngineAudioProcessor and DomainAudioProcessor.
See ARCHITECTURE.md section 5.9. No changes to native backends,
audio scheduling, resampling, or existing AudioProcessor signatures.
Event order and exact offsets preserved for on-time submissions;
late clamp, queue rejection, destination overflow and reset are
explicit. Native clock mapping, inter-graph event routing, generic
parameter events and multi-producer merging are not implemented.
New event_ingress CTest covers queue boundaries, order, rejection,
capacity, late and reset semantics, concurrent SPSC slot reuse,
direct access and adapter-driven nested composite processing
in Engine and a two-graph ExecutionDomain. Expected CTest counts:
35 macOS, 40 Linux with ALSA and examples. Developer confirmed all
local tests passed on macOS. CoreAudio 30 s regression on clean
checkout 9011bdc (UTC 2026-11-30 21:24:47) passed at FIFO target
960, block cap 512, rates 48000/44100, capacity 48000 and gain 0.1.
All running/shutdown errors, drops, underflows/overflows, recoveries
and nonfinite samples zero; domain/output 1322765 frames each.
FIFO mean/stddev 1448.859/136.912, range 946--1522 frames; SRC
mean/final +52.974/+49.858 ppm. One additional 512-frame capture
slice during shutdown, consistent with output-first stop.
Executable provenance not independently verified. CI run
46516160699 completed successfully. Race/allocation
instrumentation is pending.

5.8.2 implements scalar ParameterId/ParameterDescriptor,
ParameterEvent, ParameterBank, node metadata, explicit graph
parameter exposure and composite schema propagation. Public
dsp::GainNode demonstrates immediate sample-accurate gain changes.
Parameter IDs are scoped to event inputs, range-invalid updates
are rejected, reset restores declared defaults, and no mutable
state is shared with control threads. Metadata is explicit rather
than an automatic mapping of all internal node parameters. See
ARCHITECTURE.md 5.9.2. New parameter_control CTest covers descriptor
validation, payloads, rejection, reset, graph/composite exposure,
schema change rejection, nested audio automation and independent
domain addressing. Expected counts 36 macOS, 41 Linux with ALSA
and examples; developer confirmed all local tests passed on macOS
for b3063cd. CI run 46517646121 was still in progress at the
session checkpoint; the descendant 7ac2210 CI passed.
No backend or scheduling change; no new native hardware test
required for this increment.

5.8.3a implements ProcessingClock and TimedMidiInput, plus opt-in
clock attachment to EventIngress. Coherent lock-free clock observations,
bounded snapshot attempts, checked nominal-rate timestamp mapping,
explicit lookahead and complete short-message validation. No clock
call in unbound ingress; reset invalidates observations. This is a
processing-time clock, not a measured hardware presentation clock.
New timed_midi_input CTest covers mapping and limits, concurrent
publication, MIDI validation and queue errors, explicit timestamp
ingress, reset, and existing adapter integration. Expected counts
37 macOS, 42 Linux with ALSA and examples. Developer confirmed all
local tests passed on macOS for 7ac2210; CI run 46519247878 completed
successfully. No additional hardware regression was required because
the clock is opt-in. Native timestamp conversion, packet parsing,
MIDI device lifecycle and actual timing measurements remain open.

Session checkpoint (2026-11-30): 5.8.3a validated, no code changes
pending in this handover. Resume at 5.8.3b, not at clock implementation.
First inspect current develop HEAD and the existing native backend
layout/CMake conventions; then design and implement a coherent CoreMIDI
input increment with device enumeration/selection, lifecycle, complete
short-message decoding, timestamp conversion to the shared monotonic
timebase (explicit arrival-time fallback where necessary), serialized
single-producer queue access, diagnostics and portable tests plus an
optional macOS example for actual device validation. Avoid assuming
one packet equals one message. Preserve the existing DSP/AudioProcessor
contracts. Address callback shutdown and object lifetimes explicitly.
Do not claim hardware sample accuracy from the nominal-rate mapper.
ALSA Sequencer follows separately (5.8.3c). Prefer complete functional
increments with tests and docs, not micro-increments; verify locally
before advancing.
Smoothing, broader parameter types, state publication, multi-source
merging, physical latency and independent clock checks remain pending.

This checkpoint is suitable for resuming in a fresh development chat.
Use the repository docs and actual current files as the source of truth;
continue incremental commits to develop and local validation after each.

### 5.8.3b CoreMIDI input (locally validated on macOS, 2026-12-02)

Optional native CoreMIDI MIDI 1.0 input, one source per session,
packet decoder, relative Mach-to-steady timestamp conversion, explicit
fallback and rejection counters, nonblocking admission gate and
control-side shutdown. The existing TimedMidiInput and queue contracts
are unchanged. See ARCHITECTURE.md 5.9.4. New portable midi_packet_input
CTest; expected totals 38 macOS and 43 Linux with ALSA and examples.
The native example grafite_coremidi_input --list enumerates sources;
grafite_coremidi_input 0 15 monitors source index 0 for 15 seconds
through a paced event-only Engine. No audio device is opened. Verify
note on/off, controllers and program changes where available; inspect
accepted/delivered, late, rejection, fallback, contention and cleanup
counters.

Code commit 3a1aa4ef9dbe821a54da08439eb4a957329764ef.
The developer confirmed ALL CHECKS PASSED on macOS (Debug CTest and
Python checks; full logs not supplied). A real MIDI keyboard produced
the following successful native monitor report:

- 507 callbacks, 507 packets, 1521 bytes, 507 decoded messages.
- 507 accepted and 507 delivered; zero timestamp fallbacks.
- Zero busy callbacks/packets, invalid messages, unavailable clock,
  out-of-range timestamps, full or out-of-order submissions, malformed
  messages, skipped SysEx/orphan bytes, late events, destination drops
  and cleanup errors.
- Observed Note On with velocity 126 and Note On with velocity zero
  representing release, on MIDI channel 1, with increasing frame indices.

The first launch had an unspecified transient system error and a slow
startup while MIDI configuration was in progress; the error did not
recur. Cause unverified; monitor on subsequent runs. No exact device
model, startup timing or full test log was provided. The successful
run does not establish physical audio timing, hotplug behavior or
general callback concurrency performance. Native monitor used a
software-paced event-only Engine, not an audio device. CI run for this
commit was not yet visible when checked on 2026-12-02.

Current direction (developer preference, 2026-12-02): continue local
development and validation on macOS for now. Defer 5.8.3c ALSA Sequencer
and Linux hardware validation, without relaxing portable-core contracts.
Suggested next functional increment: minimal reusable MIDI-controlled
DSP voice and native CoreMIDI-to-CoreAudio audible synthesis example.
Define note/velocity/release and sample-offset semantics first; keep
synth application policy separate from the core. Exact next code scope
to be agreed before implementation. No new code in this checkpoint.

### First synthesis voice (locally and acoustically validated, 2026-12-02)

Portable MidiNoteController, OscillatorNode and EnvelopeNode, connected
using sampled frequency/gate/velocity signals over existing audio
ports. Monophonic last-held-note priority, legato, velocity-zero note
release, CC123, linear ADSR and phase-continuous sine. Example-local
voice graph includes existing GainNode. No core/backend API change.
See ARCHITECTURE.md 5.9.5. New monophonic_voice CTest exercises note
selection, sample offsets, oscillator phase, ADSR boundaries, zero
durations, reset and TimedMidiInput/Engine adapter integration across
different block partitions. Expected totals 39 macOS and 44 Linux
with ALSA and examples. Developer confirmed ALL CHECKS PASSED on macOS
for code commit 7f9b8aa66ce819684678fe66e5cb825c20d0f672.

Native grafite_coremidi_synth --list then grafite_coremidi_synth 0 30
0.1 1 (single command; source, seconds, gain, MIDI channel 1..16).
Start at low volume, release all notes before the end. Verify listening,
nonzero finite output, exact DSP/requested frame accounting and MIDI
diagnostics (accepted/delivered, rejection, late, drop, cleanup).
ALSA Sequencer remains deferred. Two 30 s physical keyboard runs
(channel 1, gain 0.1) were reported audible and successful:

| Metric | Run 1 | Run 2 |
| --- | ---: | ---: |
| MIDI callbacks/packets | 232 | 169 |
| Accepted/delivered short messages | 232 | 132 |
| Skipped SysEx / orphan bytes | 0 / 0 | 17 / 75 |
| Audio callbacks | 2931 | 2931 |
| Requested / processed frames | 1500672 | 1500672 |
| Finite samples | 3001344 | 3001344 |
| RMS | 0.0474098 | 0.0390977 |
| Peak | 0.0991854 | 0.0991963 |

All reported busy, fallback, rejection, late, drop, cleanup, invalid
audio callback and nonfinite sample counters were zero. Skipped bytes
are outside supported short-message delivery; exact origin unverified.
Occasional slow startup reported, without timing measurement. No
calibrated latency claim or independent CI confirmation.

### Multiple oscillator waveforms (locally and acoustically validated, 2026-12-02)

Extend OscillatorNode with setup-selected sine (default), triangle,
saw and square. Preserve the frequency input and phase convention;
use PolyBLEP for saw/square and integrated PolyBLEP for triangle.
These approximate corrections reduce aliasing, not eliminate it.
Portable oscillator_waveforms CTest checks block independence,
invalid frequencies, stereo equality, range and out-of-harmonic-bin
energy at one coherent 7 kHz test tone. Expected 40 macOS / 45 Linux
CTest tests with ALSA and examples. Native synth accepts optional
fifth argument waveform; defaults unchanged. Startup timing reports
source enumeration, graph setup, audio init/start, clock wait and
MIDI connection separately. Developer confirmed all tests passed and
all four waveforms sounded good on macOS at commit 2581de42. MIDI source
was enumerated during an intermittent lack of events; input resumed
on later launches without a code change. System origin suspected but
not established; no failed-run counters or timing values supplied.
CI not independently confirmed.

Review of klunk386/synth8 (AGPL-3.0) informed future modular modulation
and voice composition goals only. No source transferred. Prefer
explicit graph CV routing, reusable envelope generators and VCAs,
fixed voice allocation, and stable gain staging over callback locks,
dynamic voice deletion and active-count normalization. Filters, LFO,
generic modulation and polyphony follow after validation.

### TPT state variable filter (locally and acoustically validated, 2026-12-02)

New StateVariableFilterNode with setup-selected LP/HP/BP/notch,
independent per-channel integrator state, scalar base cutoff/Q via
ParameterBank and additive sampled modulation (Hz and Q). Effective
cutoff and Q clamped, coefficients cached between changes, no
reinitialization on parameter change or process allocation. See
ARCHITECTURE.md 5.9.7. New state_variable_filter CTest checks steady
sine response, resonance, stereo isolation, reset, invalid controls
and block-independent equivalence of sample events and CV.
Expected 41 macOS / 46 Linux CTests. Existing synth defaults to bypass;
optional arguments FILTER CUTOFF_HZ Q insert filter before ADSR.
Use low gain, particularly for resonance, as Q can increase peak.
Developer confirmed tests and physical listening succeeded on macOS
for deff91be. Detailed counters and CI not independently verified.
No changes to MIDI backend; ALSA still deferred.

### Modular modulation (locally and acoustically validated, 2026-12-02)

Extract shared ADSR state into adsr.hpp, preserving EnvelopeNode
and its valid-input behavior. New AdsrNode emits mono envelope;
VcaNode multiplies multichannel signal by mono gain [0,4], invalid
gain silences output. ControlMathNode adds or multiplies mono
sampled controls with fixed scale and bias. LfoNode emits free-running
bipolar sine with sample-offset rate events (0..100 Hz, Nyquist
limited); no phase retrigger. Example voice uses separate ADSR,
velocity product and VCA even without modulation. Optional final
--mod=vibrato|tremolo|wah|all (off default); wah/all require filter.
New modulation CTest covers legacy equivalence, CV math, invalid
gain, LFO rate events, reset and real voice graph across block
partitions. Expected 42 macOS / 47 Linux tests. Fixed a missing direct
EnvelopeNode include in the older regression test (571e2f0).
Developer confirmed all checks and all four audio experiments passed
on macOS at that commit. CI not independently confirmed.

### Advanced MIDI controls (locally and acoustically validated, 2026-12-02)

Extend MidiNoteController with 14-bit pitch bend (default +/-2
semitones, construction range 0..24), CC1 wheel, CC64 sustain,
CC120 All Sound Off, CC121 reset controllers and CC123 All Notes Off.
Keep first three output indices and append wheel, normalized bend,
pedal and kill pulse. Distinguish physically pressed and sustain-held
notes. CC120 resets ADSR through its new optional mono kill input;
does not reset upstream oscillator or filter state. Same-sample
events retain arrival order, final gate plus kill pulse determines
attack from zero. Example --mod=wheel maps CC1 to vibrato depth;
--bend=N sets range. Other modulation presets remain unchanged.
New midi_controls CTest covers channel isolation, pedal, bend,
reset, kill, sample order and wheel-controlled native voice graph
offline across partitions. Expected 43 macOS / 48 Linux CTests.
The reset regression test was corrected in e609c7a: Engine::reset
resets node state and timeline but does not clear external events;
the test now explicitly clears input events and exercises reset from
a non-default controller state. No DSP or engine changes in that fix.
Developer confirmed all 43 macOS CTests and the complete local
check sequence passed, followed by successful acoustic checks with
a physical MIDI keyboard (pitch bend, wheel, sustain and combined
configuration). Exact diagnostic counters and independent CI results
were not supplied. CC120/121/123 are covered by portable tests;
hardware generation of those individual messages not separately
confirmed.

### Resume checkpoint: fixed-capacity polyphony (2026-12-02)

Validated code revision: e609c7a64d84c9d1517f9ca60a935c1712008ced.
Next increment is polyphony; no polyphonic implementation yet.
Start by reviewing the existing CompositeNode, compiled graph,
event buffer, ADSR state and example voice contracts. Prefer
composition and reuse of the validated DSP nodes over duplicating
oscillator/filter/envelope algorithms. Keep musical voice policy
out of the generic graph scheduler. Define a fixed-capacity voice
pool and deterministic note allocation/lifecycle (idle, active,
releasing), release completion, sustain and channel controller
distribution, repeated-note and stale note-off semantics, and
voice stealing (prefer idle, then releasing, then active with a
documented deterministic tie-break). Initial target 8 or 16 voices.
Assess sample-accurate voice reset/retrigger and feedback of release
completion before selecting the graph composition mechanism; do not
assume CompositeNode already supports these. Avoid callback heap
allocation, locks, graph recompilation or dynamic node creation.
Use fixed, predictable gain staging rather than active-count
normalization. Validate portable offline behavior across block
partitions, overflow/stealing, reset, controller routing and finite
mixed audio; then add a native CoreMIDI/CoreAudio polyphonic example.
Treat these as design goals pending detailed review, not frozen APIs.
Group related changes into coherent increments; stop for local
validation before proceeding. Use fail-fast && chained commands.
macOS remains the immediate hardware target; ALSA Sequencer and
Linux hardware validation remain deferred.

### Fixed-capacity polyphonic instruments (locally validated)

Added portable VoiceAllocator and PolyphonicVoiceNode, explicit
prepared-graph real-time reset capability, and ADSR completion output.
See ARCHITECTURE.md 5.9.10. Fixed per-note FIFO debt, deterministic
idle/releasing/active allocation, sustain and channel controller
distribution, graph segment execution, fixed gain and reset/retrigger.
New polyphonic_voice CTest covers allocation limits, stale releases,
sustain, reset, controller events, exact release/mix and oscillator/
filter/ADSR graphs across block partitions. Expected totals 44 macOS
and 49 Linux with ALSA and examples. Developer confirmed the local
tests passed for 5b954b8b39b3e93b6c81da71b021f8df204d0703 on macOS;
detailed logs and independent CI results were not supplied.

### Native polyphonic synthesis example (locally validated)

Shared example DSP graph wiring for mono and poly modes; optional
--voices=N on grafite_coremidi_synth, otherwise original mono behavior.
All existing waveforms, filter modes, modulation presets, bend and
sustain retained. Read pool phase counts after audio stop. Fixed
master gain divided by capacity, no limiter. See DEVELOPMENT.md for
native listening checks. New portable polyphonic_synth CTest exercises
the exact example wiring, 8/16 voices, saturation, release, all
waveforms/filter modes/modulation presets, block partition equivalence
and fixed gain. Expected totals 45 macOS / 50 Linux with ALSA and
examples. Developer reported successful acoustic checks; initial two-voice
run delivered 204/204 events, processed 1500672/1500672 frames, no invalid
callbacks or nonfinite samples. Its final active=2 state was ambiguous;
the subsequent profiled runs below verified full return to idle.

### Processing profiling and polyphony benchmark (locally validated)

Opt-in --profile, portable ProcessingProfiler/ProfiledAudioProcessor,
voice allocation counters and final pressed/pedal/debt/per-slot diagnostics.
Portable offline benchmark sweeps 1..128 occupied voices, simple/full
presets, held/traffic workloads; CSV, 16 warmup blocks after initialization,
no timing-based test failures. Timings are nominal budget comparisons,
not hardware deadline or XRUN measurements. New deterministic profiler
test, allocator counter assertions and benchmark smoke test. Expected
47 macOS / 52 Linux CTests with examples (Linux also ALSA). Developer
confirmed all local tests for 86ae93a4dfead977a999610ddcd18b9521fd0970.
Native two-voice run: 70/70 events, 35/35 Note On/Off, 7 steals,
2 stale releases, 2/2 idle at end; P99 nominal load 0.505856%,
max 0.573431%. Full 16-voice run: 238/238 events, 119/119 Note On/Off,
peak 5 active / 6 occupied, 16/16 idle at end, P99 3.02305%,
max 3.73632%. Both runs zero budget exceedances, nonfinite samples,
invalid output callbacks, late or dropped events; no pending releases.
Offline sweeps reported complete for 128/256/512 frames at 48 kHz,
all 128 voices occupied in the saturation workload, no reported budget
exceedances. Native saturation at 128 voices not established. Serial
execution remains the baseline; no current case for parallelization.

### Shared polyphonic parameters (locally validated)

Separate instrument parameter event input; authoritative ParameterBank,
explicit per-bus routes, receiver schema and capacity validation,
dirty snapshot replay after assignment reset and across idle/release.
Example exposes master gain, cutoff/Q and enabled LFO rates. Added
shared_voice_parameters CTest covering exact sample values, partition
equivalence, EventIngress, invalid updates, reset/steal and schema.
Expected 48 macOS / 53 Linux CTests with examples (Linux also ALSA).
Validated together with the dynamic synthesis parameter increment
at 44017900d04fe65e1090eded4e4579cc6edeb9fd on macOS.

### Dynamic synthesis parameters (locally validated)

Added AdsrNode event parameters with stage-entry timing semantics,
ModulationDepthNode with bipolar/ratio/attenuation transforms, and
shared routing for ADSR and enabled modulation depths. Existing stable
instrument IDs unchanged; new IDs 30..33 and 40..42. New
dynamic_synthesis_parameters CTest covers exact envelope samples,
mid-stage changes, same-offset updates, kill/reset, depth transforms,
and actual two-voice instrument output across block partitions.
Updated shared_voice_parameters schema test. Expected 49 macOS /
54 Linux CTests with examples (Linux also ALSA). Developer confirmed
all local tests passed at 44017900d04fe65e1090eded4e4579cc6edeb9fd
(macOS Debug CTest and Python workflow; individual logs not supplied).
GitHub C++ CI completed successfully for that code revision:
https://github.com/grafite-audio/grafite/actions/runs/46972262188 .
No new native hardware test or Release benchmark was reported after
the shared/dynamic parameter changes.

### Session checkpoint — 2026-12-02

Combined shared/dynamic parameter increment validated; code checkpoint
44017900d04fe65e1090eded4e4579cc6edeb9fd. This closes the session.
The developer explicitly authorized fast-forward synchronization of
main to the documented develop checkpoint. No release or API stability
claim. Resume development on develop, not main; verify remote refs.

Next coherent increment: define the parameter smoothing contract before
implementing a small reusable primitive and integrating selected
continuous controls. Distinguish target settings from effective DSP
values; preserve sample-accurate scheduling, partition independence,
explicit opt-in, deterministic reset and patch replay. Identical replay
must not restart an in-progress ramp; a newly assigned voice must
inherit the current patch with an explicitly defined initialization
policy. Preserve ADSR stage-entry timing and independent oscillator/
filter/LFO state. Test same-offset changes, repeated targets, interrupted
ramps, reset, idle/steal/release and event-free legacy behavior.
Then address anti-click voice stealing separately, with bounded
preallocated state; next safe control-side state publication and MIDI
CC mapping/frontend. No reason to parallelize voice rendering based
on the existing baseline. Keep native Linux MIDI and intermittent
macOS MIDI initialization investigation deferred. Use fail-fast commands
and Debug tests; compare Release profiling after performance-sensitive
changes. No additional code changes before this checkpoint is resumed.


### Linux portable-core regression (2026-12-05)

On Alita (Linux Mint 20.3, x86_64, kernel 5.4.0-216, GCC 10.5,
CMake/CTest 3.16.3, Python 3.8.10, ALSA 1.2.2), the initial build
of checkpoint d4666f4 exposed missing std::bit_cast in libstdc++ 10.
A reused CMake cache also required regeneration on compiler change.
Code commit d6bb89aa552c0fbb2b14a96e8ee51ec50b50a291 replaces
the two bit casts with fixed-size std::memcpy operations, preserving
the little-endian 12-byte parameter payload. The existing parameter
control test now checks exact payload bytes and finite binary64 edge
values, including signed zero and subnormal values.

The developer confirmed successful Debug compilation, CTest and
Python checks with a fresh build/linux-debug directory, and supplied
the cache showing /usr/bin/g++-10, Debug, ALSA/tests/examples ON and
CoreAudio/CoreMIDI OFF. Expected counts are 54 CTests and three Python
tests; individual test logs were not supplied. GitHub C++ CI run
47493762410 completed successfully for the fix.

The next acceptance gate is a fresh Release build and the portable
polyphony benchmark at 128/256/512 frames and 48 kHz, followed by
native ALSA regressions for 5.6.7c/d. ALSA Sequencer (5.8.3c) and
native Linux MIDI synthesis remain unimplemented. No physical MIDI
device was listed by aconnect at the environment check. Keep main
unchanged pending explicit synchronization authorization. Resume
parameter smoothing after the Linux validation cycle as agreed.


### Linux Release polyphony baseline (2026-12-05)

Developer confirmed successful Release build in build/linux-release
and all three benchmark invocations. Alita: Intel Core i7-8550U,
four physical cores/eight logical threads, 1.8 GHz nominal/4 GHz
maximum, 8 MiB L3, approximately 16 GB RAM. GCC 10.5, serial voice
rendering. CSVs linux_128.csv, linux_256.csv and linux_512.csv were
supplied and analyzed; 32 configurations per file, 1000 measured
blocks each, 48 kHz. All 96 configurations reached requested peak
active voices, expected steal counts (1000 traffic, zero held),
positive RMS, no missing values. 96000 measured blocks in total.

| Frames | Over nominal budget | Worst P99 load (%) | Worst max load (%) |
| ---: | ---: | ---: | ---: |
| 128 | 726 | 219.57 | 365.10 |
| 256 | 231 | 161.03 | 198.59 |
| 512 | 541 | 302.00 | 342.99 |

Across all presets, workloads and block sizes, no budget exceedances
at 1..32 voices; at 32 voices worst P99/max load 41.52/45.97%.
At 64 voices 79/12000 blocks over budget; at 128 voices 1419/12000.
Full preset at 128 voices: mean held/traffic loads 97.84/107.93%
(128 frames), 84.59/89.46% (256), 77.66/118.22% (512).
The simple held preset had no exceedances at any capacity.
These are one-pass offline wall-time measurements, not hardware
XRUNs or native deadlines; CPU governor, thermal state, background
load and run-to-run variation were not controlled. Do not infer
a fixed real-time polyphony ceiling, recommend parallel rendering,
or select an optimum PCM block size solely from these data.
Retain serial implementation and start native Linux synthesis
validation with 8/16 voices. Profile individual DSP costs and repeat
measurements before optimization decisions.

Next: native ALSA 5.6.7c/d regression using the new Release binaries,
default PCM, 48 kHz, period/buffer 512/2048, FIFO 9600/capacity 48000,
then controlled FIFO sweeps. Review logs and listening separately;
do not change defaults yet. ALSA Sequencer remains pending.


### Linux ALSA short loopback regression and FIFO sweep (2026-12-05)

Alita, Release GCC 10.5, default PCM input/output, 48000 Hz each,
mono capture/stereo playback, DSP block cap 512, requested and
negotiated PCM period/buffer 512/2048, FIFO capacity 48000, gain 0.1.
Initial 30 s monograph run had exact playback/DSP frame accounting
and zero errors but entirely zero input. Developer identified the
system switching to a nonexistent headset microphone when headphones
are inserted; manually select Internal Microphone (Built-in Audio).
Signal returned without source or backend changes.

Manual 30 s reruns with target 9600: monograph fixed and multigraph
adaptive both had 1440000 requested/processed/written/timeline frames,
zero PCM/XRUN/FIFO errors, nonfinite samples and recoveries, and
output/pre-DSP RMS ratio 0.1. Mean FIFO 7203.521 and 7406.207 frames,
respectively. Adaptive mean correction -194.326 ppm. Acoustic routing
issue resolved by developer; no calibrated physical latency measurement.
Some input peaks reached 1.0; reduce microphone gain if clipping.

Runner report at Git HEAD 380c252 (binary built before documentation
updates, provenance not independently verified; only docs changed
since validated code d6bb89a). Multigraph adaptive, 30 s each:

| Target | FIFO mean | Observed min/max | Mean correction ppm | Result |
| ---: | ---: | ---: | ---: | --- |
| 9600 | 7152.844 | 6380/7826 | -220.049 | PASS |
| 4800 | 2589.953 | 1834/3326 | -196.466 | PASS |
| 2400 | 2314.913 | 1604/3005 | +16.648 | FAIL |

At 2400, one FIFO underflow (2200 frames) and one recovery were
already reported at the first one-second observation; no further
increments during the remaining run. All three runs had exact DSP
and playback frame accounting, zero ALSA XRUNs and PCM errors, no
FIFO drops or nonfinite samples. Steady-state occupancy statistics
exclude the first five seconds. Startup playback consumption is a
plausible explanation, not a measured cause. Runner correctly
stopped at failure (exit 1, three of four planned runs); 1200 was
not tested. Negative SRC correction is controller output, not a
direct measurement of physical clock drift.

Next acceptance gate: multigraph fixed at target 9600 (missing
manual comparison), then three short adaptive runs at target 4800
and a 600 s adaptive run at that target if all pass; a short
mixed-rate run (48000 input/44100 output, conservative target 9600)
can verify nominal resampling and rate configuration. Preserve
defaults; do not lower FIFO or change startup/SRC implementation
on this evidence alone. Continue with ALSA Sequencer after review.
Physical clock independence, native direct PCM and calibrated
latency remain separate validation tasks.


### Linux ALSA validation gate and Sequencer input (2026-12-05)

All six final loopback runs passed: fixed multigraph 9600/30 s,
adaptive 4800 three 30 s repeats and one 600 s run, adaptive 9600
48/44.1 kHz 30 s. Default PCM, period/buffer 512/2048, gain 0.1.
At 4800 short repeats mean FIFO 2471.183/2141.325/2387.242 frames,
minimum observed 1344 across repeats. Long run 28800000 frames
requested/processed/written/timeline, no XRUNs, FIFO losses, recovery,
PCM errors or nonfinite samples. Mean FIFO 3789.210, min/max 1564/5040,
first/last window mean 2526.439/4408.338, final correction -15.630 ppm.
Mixed-rate run 1323000 playback/DSP frames, no errors. All gain ratios
0.1 to reported precision. Reports at 9fad179, binaries from prior
code checkpoint, provenance not independently verified. Keep defaults.
Physical latency and independent clocks remain unvalidated.

5.8.3c first increment: ALSA Sequencer input, single selected
client/port, worker with nonblocking input and bounded poll wait,
arrival timestamp fallback for every supported short message.
Explicit native event translation, counters and terminal stop/join.
No native ALSA queue timestamp interpretation, SysEx or compound
controller expansion, hotplug/reconnect. New hardware-independent
alsa_midi_message test and event-only grafite_alsa_midi_input example.
Expected 55 Linux CTests with ALSA/examples, 49 macOS. Local build,
CI and native MIDI validation pending. Next gate: build and run
tests, enumerate sources, monitor physical or virtual MIDI events;
then integrate shared synthesis graph with ALSA playback. No changes
to portable DSP or PCM behavior.


### ALSA Sequencer monitor locally validated; native synth integration

Developer confirmed successful compilation and tests for b5af1e0 on
Alita, and a 30 s native keyboard monitor with 201 received, 201
accepted and 201 delivered events, all using receipt timestamps.
No unsupported/foreign/invalid events, clock/range errors, queue
rejections, overruns, late events, destination drops or cleanup errors.
Velocity-zero Note On messages observed. Individual CTest logs not
supplied. Transport validation is not physical timestamp accuracy.

Native Linux synthesis increment: grafite_alsa_midi_synth uses
existing mono/poly graph wiring, shared native example CLI, meter and
voice diagnostics (macOS behavior retained), ALSA PCM playback and
AlsaMidiInput, ProcessingClock/TimedMidiInput/EventIngress. Default
48000 Hz stereo, 512/2048 period/buffer, 1536 frame scheduling lead.
Optional --output=PCM on Linux. Finite playback reserves three
seconds beyond requested MIDI interval, 150 ms initial settle
after first clock publication, stop MIDI before joining natural PCM
drain. A minimum nominal tail from the published block-start anchor
is checked along with frame accounting, errors, delivered events,
nonzero finite output and polyphonic idle state. No PCM or portable
DSP implementation changes. This is an example, not a latency or
hard-real-time guarantee. Burst PCM rendering can challenge nominal
clock mapping; retain rejection diagnostics rather than silently
retimestamp. New portable native_synth_options CTest; expected
56 Linux with ALSA/examples and 50 macOS. Compilation, CI and
listening validation pending for this increment. Next gate: mono,
two-voice stealing and 16-voice full-preset playback, then document
results and resume parameter smoothing if validated.

### Linux native mono listening failure; diagnostic increment

At bef483e, the initial 30 s monophonic sine listening test failed:
developer reported stuck notes and occasional high-pitched sound.
80/80 events accepted/delivered, zero MIDI rejections, late events,
PCM/XRUN errors or nonfinite samples; exact 1584000 frames, RMS
0.0327747, peak 0.0936254, mean/max DSP load 0.861/3.780 percent.
The prior VOICES PASS did not actually inspect mono state. Do not
advance to polyphonic listening or claim native synth validation.

No cause established by static review. Add example-local monitoring
of mono pitch/gate/envelope/idle and final output silence, optional
bounded --trace=PREFIX (last option, at most 120 s) producing exact
ingress MIDI CSV, per-block CV/peak CSV and mono pre-PCM WAV after
worker join; no file I/O or allocation on processing thread. Graph
wiring returns note controller/envelope references for diagnostic
outputs; DSP semantics unchanged. Extend existing midi_controls
test with deterministic scheduled overlapping notes, velocity-zero
releases and natural tail silence, including explicit checks in
Release. Compare hardware trace with expected MIDI and audio; if
needed use aseqdump and Debug/Release comparisons. Cause and local
validation pending. main remains unchanged.

### ALSA arrival-order regression and explicit scheduling correction

At 524073e, native 30 s mono trace: 229 received, 228 accepted and
delivered, one out-of-order rejection, no other MIDI/PCM errors.
228 traced events all channel-1 Note On (115 positive velocity,
113 zero velocity releases). Note 72 repeated without an intervening
release once, eventually released; note 84 final Note On at frame
1447474 has no corresponding release. Reconstructing last-note
priority independently matches recorded pitch and gate for every
event. Final gate 1, envelope 0.7, idle 0, pitch 1046.5 Hz. Pre-PCM
WAV confirms persistent C6, final two seconds RMS 0.049108,
dominant frequency ~1047 Hz. No DSP state discrepancy established.
The rejected message was not recorded, so cannot attribute either
missing release uniquely to the rejection. Last input events occur
near the end of the session; release outside admission interval is
also possible. First failed listening run had no recorded rejection.

Clock mapping is nominal extrapolation from independently updated
anchors; monotonic arrival times can produce decreasing mapped
frames during irregular PCM block scheduling. Add explicit
TimedMidiInput::submit_arrival and queue submit_at_or_after_previous:
only the receipt-time path floors the mapped frame at the last
accepted frame. Same-frame events retain input order. Strict submit
and CoreMIDI unchanged; no changes to DSP or PCM. Report number and
maximum size of accepted corrections and bytes of last rejected
valid short message. Rejected/full events do not advance watermark.
Test deterministic regressing anchors, note-off preservation,
strict rejection, full and reset. No guarantee against all sources
of event loss or latency jitter; correction may coalesce event times.
Repeat trace and leave last five seconds silent; if unmatched notes
persist with zero rejections, compare source events and admission
window. Native synth validation remains open; main unchanged.

### Linux checkpoint and return to portable DSP development (2026-12-05)

On Alita, Linux Mint 20.3, kernel 5.4.0-216-generic, GCC 10.5,
ALSA 1.2.2, Intel i7-8550U, the default PCM audio regression and
portable Release benchmark are complete. Native ALSA Sequencer
monitor was validated with 201/201 events. Native synth examples
are implemented, but repeatable hardware MIDI validation remains
open. CI at e3df695 completed successfully (run 47525565362).
The developer has run the new native example and trace on Linux;
do not infer an unreported final local test-suite result.

Keyboard USB ID 04d9:b574 (Holtek MIDI KEYBOARD). A malformed
musical sequence was independently reproduced with aseqdump,
including spurious Note On 0/126 and implausible velocities.
A separate amidi RawMIDI capture of 336 bytes (112 complete
three-byte messages) appeared valid. The captures were not
simultaneous; the exact corruption mechanism, USB hardware versus
kernel Sequencer path, remains unestablished. Reconnecting to a
different USB port restored an apparently correct Sequencer log.
Do not filter formally valid extreme notes or assume the USB
port change is a permanent fix.

After e3df695, native mono/two-voice/16-voice runs delivered
453/352/126 events respectively with zero rejections, late events,
XRUNs or PCM errors. Mono had two forward timing adjustments,
maximum 86 frames (1.79 ms at 48 kHz). Mean/P99/max DSP budget
percent: mono 0.90/1.53/3.57; two voices 1.44/3.12/3.92;
16 full 25.88/41.06/57.86. No budget overruns. All three failed
final voice-state checks. For 16 voices 74 note-ons minus 52
note-offs equals 11 pressed plus 11 stolen-note debt; two-voice
balance 177-175+1 unmatched off = 2 pressed + 1 debt. These
balances support, but do not prove, allocator correctness.
Developer heard slight clicks in fast mono/two-voice playing.

Subsequent trace review: mono_usb2 had 227 note-ons and 226
note-offs, final F4 (65) onset at DSP frame 2170388, near MIDI
session end; release after disconnection is possible, not proven.
poly_parallel had 144 note-ons and 144 note-offs, no outstanding
notes in reconstructed input history, last event about 27.148 s,
pre-PCM signal silent after about 27.30 s, consistent with the
150 ms release. No spurious extreme notes in either trace.
Independent aseqdump parallel log had 160 on/off pairs but a
different sequence, so cannot establish exact delivery equivalence.
The terminal summary of poly_parallel was not supplied; final
allocator counters for that run remain unconfirmed. This is a
successful recorded DSP release, not complete native acceptance.

Next session: return to macOS as primary development platform;
retain Alita for cross-platform regression. Fetch and verify
develop, review current documentation, cleanly rebuild and run
macOS Debug CTests (expected 50), Python tests and Release native
mono/poly smoke/listening tests before changing DSP. Continue on
develop with opt-in sample-domain parameter smoothing, including
an explicit velocity transition policy for mono legato, then
bounded anti-click stealing, state publication, MIDI CC mapping
and native frontend. Preserve sample-accurate target changes,
block partition invariance, no allocations/locks in processing,
and distinguish target values from effective smoothed values.
Voice resets/replay must not restart ramps on unchanged targets;
initialize new assignments without accidental default ramps.
Retain existing ADSR stage-entry duration semantics. Do not
introduce blanket pitch glide or change discrete controls silently.
Clicks remain a listening observation, not a confirmed root cause.

RawMIDI alternative, stable ALSA clock estimation, general MIDI
loss recovery, physical latency and independent clock verification
remain follow-up work. Do not postpone portable DSP progress on
the unresolved device-specific MIDI issue. No code change in this
checkpoint. main stays at d4666f4 pending explicit authorization.

### macOS regression and scalar smoothing (2026-12-06)

Developer reports successful Debug/Release and Python checks and native
mono, two-voice and full 16-voice listening on 460f9b4. Final counters
were not supplied. Controller enumeration was empty because the Alesis
controller was off. The developer noticed lower volume at capacity 16,
consistent with existing master/capacity scaling and modulation.
CI for 460f9b4 passed on macOS and Ubuntu GCC/Clang.

Implemented opt-in linear scalar and mono legato velocity smoothing,
assignment initialization events, and fixed polyphonic mixing options
(capacity default, sqrt, unity). Native examples use 5 ms by default;
--smooth-ms=0 enables direct comparison. No changes to ALSA transport,
ADSR duration semantics, pitch or hard stealing. Added deterministic
ramp, gain partition, velocity, master gain and voice assignment replay
tests; the existing dynamic synthesis partition test now enables
smoothing. Expected 51 macOS CTests; local tests and acoustic/performance
checks pending. Next: validate this increment, then bounded anti-click
voice stealing.

### Parameter smoothing validation and anti-click stealing (2026-12-06)

Developer confirms all tests passed for 96650bc; C++ CI run 47651057994
also completed successfully. Individual acoustic/profiling counters
were not supplied. Retain the 5 ms native scalar smoothing default.
Future work: explicit logarithmic interpolation for positive quantities
and exponential time-constant smoothing; no curve change in this step.

Implemented opt-in bounded last-sample voice transition with unchanged
allocator and immediate child reset/processing. Native examples use 3 ms
(default core remains disabled); --steal-ms=0 restores hard stealing.
Transition and pending counters are reported by both native synths.
Extended portable tests for boundary continuity, repeated/same-offset
steals, sustain, stale offs, release-tail drainage, reuse, kill, reset,
and block partition invariance. Benchmark now accepts optional integer
STEAL_MS (default 3) and enables 5 ms scalar smoothing for both A/B runs;
CSV appends steal_ms and steal_transitions. No new CTest target; 51
expected on macOS. Local/CI and native acceptance pending.
Next: validate transitions and profile, then state publication.

### Anti-click validation and waveform-preserving reserve (2026-12-06)

Developer reports all tests, acoustic checks and offline benchmarks
passed for 60b07fa, with no audible clicks. C++ CI 47652087888 passed.
The previous benchmark comparison indicated negligible mean overhead
for the held-sample bridge; no independent hardware deadline guarantee.
Keep it as the bounded fallback. At developer request, implement actual
outgoing waveform continuation using a preallocated auxiliary graph
reserve before publishing voice state to the application control plane.

5.9.19: optional VoiceOverlapSpec, nominal allocator unchanged,
reserve ownership exchange, bounded external fade of the outgoing
waveform with frozen voice controls/patch and incoming fade-in.
Default zero reserve retains previous examples/API behavior. Native
--reserve=N and --overlap-ms=MS, positive --steal-ms fallback required.
Add numerical phase-continuation, fallback, repeated steals, reuse,
sustain/kill/reset and partition tests plus complete synthesis patch
regression. Benchmark accepts reserve and overlap duration arguments,
reports overlap counts, fallbacks and peak tails. Existing CTest count
unchanged (51 expected macOS). Local build, CI, listening and profiling
pending for this new increment. Next state publication after validation.

### Overlap validation and state publication (2026-12-06)

Developer confirms tests and acoustic checks passed for e1f2f8d;
C++ CI 47654050013 succeeded. Three supplied offline benchmark CSVs
contain 32 configurations each, 1000 blocks/configuration. Zero
budget overruns in all 96,000 blocks. Reserve 4 at 512 frames:
16000/16000 waveform overlaps, zero fallbacks, peak one tail
(10 ms duration vs 10.67 ms steal interval). Stress at 128 frames,
reserve 1: 3502 overlaps, 12498 fallbacks, peak one tail.
Full traffic at 16/128 voices: baseline mean 2.973/23.258 percent,
reserve 4 mean 3.082/23.655 percent. Held RMS matches baseline.
Worst load in baseline/reserve4/stress: 30.704/34.045/31.683 percent.
Simultaneous saturation of four tails has not been profiled; no
native deadline claim from offline results.

5.9.20 implements opt-in SPSC latest snapshot and polyphonic
instrument state publication with preallocated payload storage,
explicit target versus effective master gain, physical IDs and
auxiliary tail identity, reset/sequence/frame semantics, live
native --state display on the consumer thread. Added state_publication
CTest (expected 52 macOS, 58 ALSA Linux), concurrent mailbox stress
and exact instrument state/ownership/reset checks. Local/CI and
live checks pending. Future MIDI CC mapping uses existing scheduled
parameter events; generic per-node effective values and mono
publication remain separate follow-up work.

### State publication validation and application control (2026-12-06)

Developer confirms tests and live state checks passed for 8229943;
C++ CI 47655276680 succeeded. Additional supplied
overlap_reserve4_stress.csv: 32 configurations x 1000 blocks at
48 kHz/128 frames, 4 reserve graphs, 20 ms overlap, 3 ms blend.
All traffic cases reached peak four tails, no budget overruns in
32000 blocks. Full traffic 16/128 voices mean load 3.632/25.763%,
P99 4.241/28.967%, max 4.561/41.622%. With >=2 nominal voices
each traffic row had 500 overlaps and 500 fallbacks; with one
voice, 4 overlaps and 996 fallbacks. At 2.667 ms inter-steal
interval the 3 ms sample blend never finishes before the next
single-slot steal; current policy disallows preserving its
composite waveform as a detached graph. Document as future
optimization; no native deadline inference from offline results.

5.9.21 adds setup-only MIDI CC binding with linear/log mapping,
sample-accurate conversion into ordinary ParameterEvents, dedicated
application-side ParameterInput with frame/time/arrival scheduling,
and native --cc-map/--control-demo, with state display and delivery
diagnostics. Equal-offset application updates follow MIDI. New
parameter_input CTest covers mapping validation, queue/timestamp
failure modes, channel filtering, precedence, sample values,
controller lifecycle and partition invariance. Expected 53 macOS
CTest targets (59 ALSA Linux). Local/CI and live validation pending.
Next: first application/frontend prototype and its lifecycle,
after checking control-plane acceptance. No GUI toolkit selected yet.

### Control-plane validation and Runtime Host (2026-12-06)

Developer confirms all tests and native verification passed for
55dbfb5 (5.9.21); C++ CI 47656449322 succeeded. The 5.9 synthesis
and control foundation is validated on macOS. Linux native MIDI
hardware limitations remain as previously documented.

Approved architecture discussion: Engine is the single-graph executor,
libgrafite the C++ library, Runtime Host reusable lifecycle/resource
code, grafited the optional independent executable exposing that
infrastructure to clients. Begin the daemon incrementally rather than
build a temporary synth-only server. First browser frontend controls
C++ DSP; native clients and embedded use remain possible. Monorepo and
optional dependencies retained. Long-term mixed multichannel device
and file streams, independent FIFOs, asynchronous file workers,
history buffers and separate device/DSP/transport timelines are
documented in ARCHITECTURE.md 6.3. Mixer/multitrack/DAW prospects do
not impose extra immediate features on the core.

5.10.1: RuntimeHost owns fixed ExecutionDomain, clock, ingress and
DomainAudioProcessor. RuntimeSession<Driver> owns the one-shot driver,
with explicit start/stop/optional wait, failure cleanup, single active
session and stopped reset. Both native synth examples migrated without
changing their CLI, graph topology, control source, profiler or backend
selection. Diagnostic views remain setup-bound and processing-owner
only. New runtime_host CTest exercises independent mono/stereo buses,
three graphs with same-block route, separate event queues and exact
sample values, clock/zero frames, lifecycle rejection, successful
wait/stop, injected failures, active scope exit and reset/restart.
Expected 54 CTests macOS (60 ALSA Linux). Local build, C++ CI and
native regression pending for 5.10.1. Next: 5.10.2 minimal grafited
after validation. No daemon executable, protocol or dynamic device
management implemented yet; host quiescence depends on its driver
contract. Native CoreAudio remains prototype mono capture/stereo output.

### Runtime Host validation and initial grafited (2026-12-06)

Developer confirms tests and native verification passed for b80a374
(5.10.1); C++ CI 47661910041 succeeded. 5.10.2 adds the actual
optional grafited executable in apps/grafited, using the validated
host/session and predefined polyphonic synth. It runs in foreground
until SIGINT/SIGTERM or optional duration. CoreAudio/ALSA native
outputs are optional; MIDI source selection is optional; explicit
paced null mode and deterministic offline --self-test work without
audio hardware. Separate MIDI and parameter queues, snapshot display
and scheduled demo exercise the existing control plane. No IPC,
network listener or GUI. Shutdown cancels rather than guaranteeing
musical release/drain of scheduled events. ALSA continuous processor
playback uses explicit nullopt limit and stopped continuous diagnostics;
finite behavior is preserved. Extended ALSA null test plus three
grafited CTests (self-test, paced smoke, rejected producer conflict).
Expected 57 macOS and 63 ALSA Linux CTests with daemon/examples/tests
enabled. New code build, CI and physical native validation pending.
Next: 5.10.3 local client control protocol, including ownership,
error semantics and local-only security; no browser-side synthesis.

### Initial service validation and local HTTP (2026-12-06)

Developer confirms tests and checks passed for 3534f68 (5.10.2);
C++ CI 47663149968 succeeded. macOS self-test: 48000 frames, MIDI
4/4, parameters 2/2, final idle, peak 0.0234922; paced null 96768
and CoreAudio 97280 demo frames, same reported peak, zero late/drop/
nonfinite. Indefinite null stopped via Ctrl-C at 841728 frames,
healthy=1, silent. Physical CoreMIDI 16 voices/4 reserve: 903680
frames, 96 accepted/delivered, zero late/drop/full/out-of-order/
cleanup/nonfinite, peak 0.0562429, healthy=1. No mapped CC observed
in that run. No samplewise equality or Linux native acceptance claim.

5.10.3 adds opt-in local HTTP/JSON v1 with loopback-only bearer
auth, Host/Origin validation, bounded serial nonblocking transactions,
instrument/schema/state/status queries, parameter writes, virtual
notes, panic and shutdown. Physical MIDI and parameter writes may
coexist; virtual MIDI conflicts with physical/demo. Demo owns both
queues. No GUI, production HTTP or multi-client note ownership.
New Python stdlib end-to-end CTest grafited_local_http on POSIX
when Python3 found. Expected 58 macOS/64 ALSA Linux tests with
daemon/Python enabled. New build/CI/native validation pending.
Next: first same-origin browser frontend (5.10.4).

### Local protocol validation and first frontend (2026-12-06)

Developer confirms all tests and native/manual HTTP checks passed
for a892a83 (5.10.3); C++ CI 47666974591 succeeded. Decision:
retain in-tree TCP/HTTP implementation, no external networking
library; future native TCP/Unix-socket/WebSocket adapters may
share the control API. Minimize dependencies and defer new
transports until justified.

5.10.4 implements the first same-origin browser synth controller
in apps/grafited/web, embedded at build time. Public exact GET
asset routes retain Host/Origin restrictions; API bearer auth
unchanged. CSP and no-referrer added. Token stays in browser
memory. Schema-derived parameter sliders, coherent snapshot
display, voice states, C3-C6 virtual keyboard, computer keys,
ordered bounded note requests, coalesced parameter updates,
explicit panic and uncertainty recovery. Physical MIDI mode
allows parameters and monitors notes; demo is read-only.
No external JS/C++ dependencies, WebSocket, browser DSP,
runtime graph editing or preset persistence. Extended existing
HTTP integration test checks assets and authentication. Expected
58 macOS/64 ALSA Linux CTests with Python/daemon enabled.
New build/CI and actual browser validation pending. Next:
consolidate frontend usability and review multigraph hosting
before 5.10.5.

### Frontend consolidation (2026-12-06)

C++ CI 47699141184 passed for e0ea493 (5.10.4). Developer reported
a transient bind failure (no listening PID observed, later restart
worked), consistent with TIME_WAIT but not proven. A physical MIDI
run then produced 2396672 frames, zero accepted/delivered events,
zero peak/nonfinite and healthy=1. Developer subsequently confirmed
audible operation recovered; suspected macOS power connection
disturbance is not established. No evidence requiring a DSP or
CoreMIDI lifecycle redesign. Full manual browser checklist not
explicitly reported. Native Linux remains deferred.

5.10.4b adds SO_REUSEADDR (not SO_REUSEPORT), address/port-specific
bind diagnostics and same-port restart/exclusive live listener
checks in the HTTP integration test. Report selected native MIDI
source index/name/endpoint and existing stopped-only detailed
diagnostic counters. No-input is informational; loss/rejection
conditions are explicitly reflected in the health result.
No new dependencies, no callback changes or live reads of stopped
statistics. Expected CTest count unchanged (58 macOS/64 ALSA
Linux with Python). Build/CI/manual validation pending.
Next: 5.10.5 fixed multigraph instrument hosting with qualified
resource routing; keep graph mutation and persistence separate.

### Fixed multigraph instrument hosting (5.10.5a)

Initial multi-instrument daemon path implemented after listener/MIDI
consolidation. --instruments=1..4 creates independent instances
of the validated synth; one instrument is default and unchanged
in signal path. For N>1 require --listen (no --demo), fixed
stereo fan-in graph with static 1/N normalization. Domain IDs
1..N instruments, N+1 mixer. Shared processing clock and backend,
separate queues and schema/state adapters. Native MIDI owns
instrument 1 only; other instruments remain virtual-MIDI capable.
The API now routes resource IDs, lists capabilities and graph count;
parameter changes/note/panic are scoped. Browser still controls
instrument 1. No dynamic routing/loading, persistent IDs,
general module registry or runtime graph mutation. New
grafited_multigraph_self_test compares the actual mixed samples
against both diagnostic outputs, checks independent target changes
and final idle. Existing HTTP integration extends to a two-instrument
session, resource addressing, isolation and scoped panic.
Expected CTest count: 59 macOS/65 ALSA Linux with daemon/Python.
Build/CI and native acceptance pending. See ARCHITECTURE.md 6.9.
Next: validate both increments, then instrument selection and
generalize factory/configuration model.

### Consolidation and multigraph validation checkpoint (2026-12-06)

Developer explicitly confirms all requested checks for 5.10.4b and
5.10.5a passed on macOS, including the combined Debug/Release and
Python regression, single/multigraph self-tests, HTTP integration,
native two-instrument audio and mixed physical/virtual MIDI checks.
No additional numerical logs supplied; do not infer measured latency
or detailed performance counters. C++ CI 47702444231 (1789ff0,
listener/MIDI consolidation) and 47702874928 (13eb9f7,
fixed multigraph) both succeeded. Latest validated code revision:
13eb9f733cd6ab3849f082a27574124130a8f72a.
Expected CTest count with Python/daemon: 59 macOS/65 ALSA Linux.
Earlier intermittent no-input symptom resolved; cause unproven.
Native Linux regression and full recorded browser usability checklist
remain open. No new dependencies introduced.

Stop development here for this session. Next increment 5.10.5b:
add browser instrument selection based on registry metadata, with
resource-scoped state, parameter writes, note ownership and panic.
Ensure switching cannot misroute queued/in-flight commands or strand
held notes; keep release and uncertain-connection recovery explicit.
Preserve the single-instrument behavior and add appropriate tests
without adding a JS framework. Then review a reusable typed module/
factory registry and declarative fixed graph/routing configuration;
derive their interfaces from the actual implementation, not a synth-
specific or speculative plugin model. Group related changes but
validate at a meaningful boundary. No live graph replacement, new
transport or external dependencies without a demonstrated need.
Static mixer normalization and 1..4 instance limit are provisional.
Persistence/session/transport work follows in 5.10.6.

### 5.10.5b — Multi-instrument frontend (2026-12-07)

Implemented resource selection, qualified commands, switch drain and
explicit recovery on the original resource. No DSP or HTTP API changes.
Node.js controller regression registered in CTest when available; the
existing HTTP integration checks the selector asset. Expected count
with Node.js: 60 macOS / 66 ALSA Linux (otherwise unchanged).
Developer confirmed ALL CHECKS PASSED (Debug/Release, Python, JS)
and functional browser controls on 2026-12-07. CI 47783175117
(03005db) completed successfully. Browser testing was silent;
native audio and physical MIDI verification remain deferred.
Software validation accepted; no new hardware acceptance claim.

### 5.10.5c — Setup-time module registry and factories (2026-12-07)

Implemented explicit ModuleRegistry, typed constructor options and
factory construction, configured port/parameter metadata inspection,
nine built-in native node recipes and Graph::adopt_node. Existing DSP
algorithms, native synth graphs, daemon and audio runtime unchanged.
New module_registry CTest uses Release-active checks, validates
registration/configuration/metadata and processes a factory-created
node in a compiled graph. Expected counts with Node.js: 61 macOS /
67 ALSA Linux. Developer confirmed compilation, tests and verification
on 2026-12-07. CI 47784956009 (71ae4f7) succeeded. Software accepted;
no hardware test required for the setup-only change.

### 5.10.5d — Declarative graph construction (2026-12-07)

Implemented GraphDefinition, GraphBuilder and GraphBindings. Typed
audio/event internal and boundary connections, configured parameter
exposure and reusable definitions. Existing Graph/CompiledGraph handle
validation and execution; no changes to daemon or runtime. New
graph_definition test covers actual DSP output, sample-accurate events,
event relay routing, independent builds and invalid definitions.
Expected counts with Node.js: 62 macOS / 68 ALSA Linux. Developer
confirmed all tests passed on 2026-12-07; CI 47786017715 (70b5f93)
succeeded. Software accepted.

### 5.10.5e — Configurable multigraph hosting (2026-12-07)

Implemented DomainDefinition/DomainBuilder with named graphs and
qualified audio routes, and RuntimeDefinition/RuntimeBuilder with
ordered backend buses and named event ingress queues. Existing domain
compiler, runtime host, sessions and DSP remain unchanged. The new
runtime_definition CTest uses Release-active checks for heterogeneous
graphs, fan-in/fan-out, sample-accurate events, independent runtimes,
reset and invalid configurations. Expected counts with Node.js:
63 macOS / 69 ALSA Linux. Developer confirmed all local tests passed
on 2026-12-07. CI 47841342064 completed with Linux GCC and Clang
successful; macOS job cancelled (no result, cause not established).
Local macOS testing passed; full CI matrix not confirmed for 5.10.5e.
No hardware required for the new regression.

### 5.10.5f — Generic application hosting integration (2026-12-07)

Migrated grafited's existing synth/mixer topology to the declarative
runtime builder. Extracted the reusable native synth factory from
the existing graph helper, kept all voice configuration and control
semantics, added whole-bus descriptor exposure with validation.
Existing offline synth and multigraph self-tests and HTTP integration
exercise the new path. CTest counts unchanged (63 macOS / 69 ALSA
Linux with Node.js). CI 47844582449 (64c7986) and 47844761410
(3351026) succeeded. Developer confirmed the browser synth works
with native CoreAudio output on 2026-12-07. The full local test
transcript was not separately supplied for 5.10.5f; physical MIDI
and remaining native Linux acceptance are still open. No arbitrary
recipe loading yet.

5.10.5 is complete at the current software/functional acceptance
scope. Independent review follow-up agreed on 2026-12-07: perform
5.10.C1–C5 before 5.10.6. Then design session/resource identity,
versioned configuration and persistence, separating configuration,
presets and transient DSP state. No live graph replacement or musical
transport assumed in the first step. See the current checkpoint above.

Developer requested comprehensive library and tool documentation once
interfaces mature. Roadmap now records library guides, API and DSP
reference, implementation contracts, developer guides, tool manuals,
protocol/configuration and validation documentation. Maintain current
technical docs incrementally; full manual milestone remains planned.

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
- Backend layout still contains unused scaffolding in src/backend and
  include/grafite/backend. develop/WRITE_TEST.md is a cleanup candidate.
  Neither affects the next code increment.

The independent review identifies actionable correctness and validation
risks in the existing design. Several were verified statically on
360b7dd; experimental reproductions have not been independently rerun.
These justify consolidation, not a change of architectural direction.
See the assessment for evidence and prioritization. This is not a
comprehensive real-time safety certification.
