# Development checkpoint

Updated: 2026-12-08.

## Current checkpoint — start here

| Item | Value |
| --- | --- |
| Repository | grafite-audio/grafite |
| Active branch | develop |
| Latest locally validated software checkpoint | 34d851cdbf5fbbf81d389e80a6c0e58a7bfc3854 (5.10.6e2b closing review; maintainer confirmed ALL CHECKS PASSED on macOS) |
| Latest complete successful software CI | 48105093114, 5.10.6e2b closing review (all eight jobs successful) |
| main synchronization | Completed 2026-12-08 at 5e432fe; subsequent work on develop only |
| 5.10.5a–f | Complete at recorded software/functional scope |
| 5.10.C1a | Local software and six-configuration CI passed |
| 5.10.C1b | Local macOS and eight-configuration CI passed |
| 5.10.C2 | Local tests, physical MIDI and CI passed |
| 5.10.C3 | Corrected local tests and CI passed |
| 5.10.C4 | Local checks and all eight CI jobs passed |
| 5.10.C5 | Local checks, static audit and all eight CI jobs passed |
| 5.10.C6a | Local Debug/Release and repeated corrected tests passed; all eight CI jobs passed |
| 5.10.C6b | Local software and native MIDI/audio checks confirmed; all eight CI jobs passed |
| WebUI keyboard | Local visual and functional acceptance; all eight CI jobs passed |
| 5.10.6a | Local full software suite and all eight CI jobs passed |
| 5.10.6b | Revised JSON local suite and all eight CI jobs passed |
| 5.10.6c | Local full suite and all eight CI jobs passed |
| 5.10.6d | Local software/native validation and all eight CI jobs passed |
| 5.10.6e1 | Standalone synth extraction accepted; maintainer checks and all eight CI jobs passed |
| 5.10.6e2a | Local checks passed; CI 48096192763 7/8 successful, macOS Release cancelled |
| 5.10.6e2b1 | Local macOS checks passed; CI 48101986508 all eight jobs successful |
| 5.10.6e2b2 | Local macOS checks passed on 55f8bcf; included in accepted closing review |
| E2b closing review | Local macOS checks and all eight CI jobs passed on 34d851c |
| E2c1 | Maintainer macOS checks passed on a3c2213; CI 48112620107 all eight jobs successful |
| E2c2a | Maintainer macOS checks and physical MIDI polyphonic session passed on 3ec5751; CI verification pending final macOS Release job |
| E2c2b | Bounded shared-ingress arbitration candidate; validation pending |
| Next | Validate E2c2b; then E2c3 emergency control / applied state |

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
tests and checks passed; full transcript not supplied. CI 47908842628
completed successfully in all eight configurations. No new CTest entry;
counts unchanged.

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
The maintainer confirmed all C5 local checks passed (Debug, Release,
portable install and sanitizer verification were requested; no complete
transcript supplied). A final read-only audit found no blocking defect:
seven consecutive commits, 156 affected paths relative to c62ba17,
1406 legacy assert calls removed and none added, all 78 prior static
CTest names retained, archive text verified identical, no stale active
paths in the checked documents/scripts. The diff whitespace check covers
available patches, not an independent full build. CI 47911163699 passed
seven jobs; macOS Release was cancelled with no executed steps and no
available log. The specific job 146948692086 was resubmitted (attempt 2).
On 2026-12-08, remote job results confirmed all eight configurations
completed successfully, including macOS Release (job 146961796597).
C5 software acceptance is complete.
The maintainer authorized a fast-forward of main after validation; no
release/tag or history rewrite authorized. Historical checkpoint text is
archived verbatim.

The developer confirmed local software tests for 5.10.5b–e and
successful browser audio with CoreAudio after 5.10.5f. The full local
5.10.5f regression transcript was not separately supplied. Historical
pre-C1 Release assert-based results had incomplete coverage.

See [assessment](reviews/2026-12-07-ASSESSMENT.md),
[roadmap](ROADMAP.md) and architecture sections 6.15–6.20. C5 CI acceptance is complete; the original review documents and experimental probes
are not committed. Multicore DSP is an explicit later milestone.

Current native limitations remain: final Linux MIDI/daemon acceptance, direct
PCM and independent hardware clock tests, measured latency and tuning.
Software-only work can proceed; explicitly record hardware deferrals.

## Current work: 5.10.C6

The maintainer approved the bounded operational-robustness increment
on 2026-12-08 after the third independent review. C6a isolates live HTTP
faults from audio processing, bounds admission attempts, backs off
resource exhaustion for 50 ms, discards unconfigurable peers, uses a
250 ms absolute header deadline and a separate one-second response
deadline, and replaces only empty peers at least 50 ms old when a
replacement is accepted and configured. Final control diagnostics are
reported separately from audio health. Startup errors remain fatal;
a failed live HTTP service is disabled, without automatic retry, and
reported as a nonzero eventual exit. API v1 and SPSC ownership remain
unchanged. New local_http_resilience test injects errors and uses a
controlled monotonic clock with real loopback sockets. The maintainer
confirmed local Debug/Release and ancillary checks passed at c29a43b.
CI run 48014619476 passed seven of eight jobs; macOS Release failed
local_http_resilience at the fixed two-poll dispatch assertion, while
the HTTP integration passed. The test now waits for observable accept
and dispatch progress using a bounded real-time deadline while keeping
the injected policy clock frozen. Partial-request testing waits for
socket readability before advancing the policy clock. Production code
is unchanged in this correction. The maintainer confirmed the requested
repeated local tests passed, and corrected CI run 48017913892 passed
all eight jobs. C6a software acceptance is complete.

C6b adds scoped and global emergency control via a lock-free request
and in-flight bitmask, consumed at valid nonzero processing boundaries
before ingress. The processing owner cancels the published pending MIDI
prefix (including future events), clears voices/tails/debt and sustain,
and preserves parameter targets, parameter ingress and MIDI producer
ownership. Concurrent later MIDI publications may sound normally;
the producer timestamp watermark is retained. Global scope is captured
together; repeated requests may coalesce. Acknowledgement follows
completed DSP and snapshot publication. The app-local decorator
forwards render-batch hooks. API v1 adds explicit capabilities, global
Panic and live transport/panic diagnostics; the browser waits for
acknowledgement without retrying a mutation. CTest grafited_panic covers
synchronous and concurrent processing, including full MIDI queues,
physical-source ownership without hardware and actual sample silence;
TSan adds this targeted regression. Expected normal counts 74 macOS /
80 ALSA Linux. The maintainer confirmed the requested local software
and native checks passed on 2026-12-08 (full transcript not supplied).
CI 48020351022 completed successfully in all eight jobs, including the
new TSan regression. C6 software and macOS native acceptance complete.
Linux native validation remains open. Remaining review observations
are tracked in ROADMAP.md.

A separate frontend-only refinement requested by the maintainer fixes
black-key overlap using absolute positioning at equal white-key seams,
keeps disabled monitor keys opaque and maps two physical QWERTY rows
to C4–B4 and C5–C6. Labels show the active shortcuts. Existing SPSC,
HTTP and DSP paths are unchanged. New controller regressions cover the
actual keyboard events and geometry metadata. The maintainer confirmed
functional and visual acceptance; all eight CI jobs passed (48022468334).
For manual WebUI launch omit --state by default: periodic terminal
snapshots interfere with copying the startup token. Consider a separate
private token file later; never include credentials in a session.

## Next work: 5.10.6

5.10.6a introduces grafite::session (header-only): typed session
definition, scoped stable keys and editable labels, schema version 1,
explicit versioned module contracts for nine registered built-ins,
symbolic links and parameter exposures, logical bus/queue identities
and conversion to RuntimeDefinition. SessionBuilder builds independent
candidates using the existing RuntimeBuilder. No file format, parser,
credential, live state capture or daemon integration. Contract providers
must maintain stable semantics and consistent factories; configured port
counts are checked during inspection. New session_definition CTest
covers validation, custom event routing, reorder/rename, independent
hosts and actual sample-accurate processing. The installed and
add_subdirectory consumer tests also build a typed session through the
public package. Expected normal counts
75 macOS / 81 ALSA Linux. The maintainer confirmed the full local
suite passed; CI 48031881995 passed all eight jobs. 6a accepted.

5.10.6b introduces setup-only session_json.hpp and session_file.hpp
with a private bounded UTF-8 JSON parser/writer, explicit schema/format
and untagged constructor option scalars, deterministic readable/compact
output and staged same-filesystem replacement. No new dependency,
credential or DSP-path change. Structural decoding is separate from
semantic SessionBuilder validation; only schema 1 is supported.
Resource limits: 8 MiB document, 1 MiB decoded string, depth 48,
250000 values and 128-byte numeric tokens. Saving is not crash-durable
and assumes trusted directories; no in-place truncation. New CTest
session_serialization covers all fields, strict syntax, Unicode, limits,
numeric precision, deterministic mutations, file replacement and
failure preservation. Existing session_definition and external
consumers now test JSON round trips; the checked-in gain example
is loaded and built by session_definition.
Initial tagged codec CI 48039851031 passed; local validation had not
started. The maintainer approved simplifying schema 1 before acceptance.
The registry-aware reader resolves option types without lossy integer
coercion; the lexical reader preserves typed writer round trips. The
direct C++ registry/builder remains strict. Numeric boundary and
invalid-type tests extended; example and format documentation updated.
No compatibility reader for the unreleased tagged draft. Expected
normal counts 76 macOS / 82 ALSA Linux. Revised local suite confirmed
by maintainer; CI 48046685515 all eight jobs passed. 6b accepted.

6c adds sparse session parameter_state, graph-local versioned presets,
compatibility checks, JSON/file helpers reusing the existing codec and
staged replacement, and applied-target capture while quiescent.
The optional Node::parameter_target accessor reads ParameterBank values
for gain, ADSR, LFO, modulation depth, SVF and PolyphonicVoiceNode.
RuntimeHost rejects capture while running; no generic live snapshot,
no inference from queued events. Caller-owned coherent requested/live
published snapshots may be passed explicitly to make_preset. Builder
validates complete initial state before building, queues initialize
events at frame zero on fresh hosts, and validates per-queue and
per-port capacity. with_preset overlays a private definition copy,
not a live host. Reset clears queues/state; rebuild for restored startup.
New session_preset regression covers samples, smoothing, applied vs
pending, compatible cross-graph recall, errors and file replacement.
Expected normal counts 77 macOS / 83 ALSA Linux; maintainer confirmed
full local checks passed and CI 48076029742 passed all eight jobs. 6c accepted.
The maintainer approved clarifying 6d generic host and 6e extraction of
the synth application (logical separation first, no repository split).
See ROADMAP.md and architecture 6.25.

6d adds --session=FILE, --save-session=FILE, generic SessionRuntime,
session service and software-paced multi-bus null driver. Nine built-in
module contracts, symbolic graph/queue/parameter discovery and control
via existing authenticated loopback HTTP v1. Live parameter state is
requested, not applied; clean shutdown captures actual targets and
stages save, skips save on unhealthy DSP/transport. Null inputs are zero,
outputs discarded; native CoreAudio/ALSA playback is one stereo bus
and no audio inputs. Generic raw short MIDI queues are those without
exposed parameter schemas, not inferred MIDI receiver capabilities.
No physical MIDI binding, generic emergency Panic or generic live
applied publication yet. Legacy synth mode is unchanged, with the
Meter extracted to shared application support. New example
monophonic.session.json uses existing nodes only. New smoke and
external Python client integration test cover multi-graph/multi-bus,
actual nonzero audio, authentication, symbolic updates and save/reload.
Expected complete counts 79 macOS / 85 ALSA Linux. Maintainer confirmed
all local software and native checks. CI 48078628804 passed all eight
jobs; 6d accepted. See GRAFITED_SESSION.md.

6e1 physically separates the synth into apps/synth and grafite_synth.
The generic grafited requires --session; no embedded assets, synth
options, recipes or instrument-specific routes. Common lifecycle,
options, JSON and local HTTP are under apps/common/service; public
assets are explicitly opt-in only for the synth application. Independent
GRAFITE_BUILD_DAEMON and GRAFITE_BUILD_SYNTH flags, independent-build CI
check, existing synth regression names retained but target the new
binary. No DSP or polyphonic runtime behavioral redesign. A standalone
stdlib Python sessionctl demonstrates generic symbolic API usage and
is invoked by the HTTP integration test. Expected complete counts
80 macOS / 86 ALSA Linux. 6e1 CI 48081853294 initially passed six
jobs; macOS Debug and Release were cancelled and resubmitted. All
eight jobs subsequently completed successfully, verified 2026-12-08.
The maintainer confirmed ALL CHECKS PASSED after the validation
instructions; individual native-test transcript and counters were
not supplied. 6e1 accepted at this reported scope. Documentation-only
review commit 8d60709 has identical software to 135cb56; its separate
CI 48091308581 had seven successful jobs and macOS Release queued
when checked. No further functional changes.

2026-12-08 extension design review: two independent application
models approved (standalone with local DSP, orchestrated with central
DSP in grafited); no requirement for dual-mode synth. See
EXTENSION_ARCHITECTURE.md and architecture 6.28. Review confirms
existing node/registry/composite/voice abstractions can be reused.
6e2 will address coordinated provider registration, typed hierarchical
composition and explicit event/control capabilities. 6e3 adds client
SDK and independent clients controlling a precomposed connected
session. Future plugin SDK/optional loader and dynamic resource
orchestration are distinct milestones. Favor a narrow versioned C ABI
with wrappers, evaluate CLAP/LV2 adapters before freezing it. Keep
core portable, plugin host optional, control and DSP ownership
separate. No plugin code, live graph replacement, or new API introduced
by this review. Keep native I/O and multicore milestones explicit.
6e1 acceptance complete. E2a implemented: setup-side ModuleCatalog,
transactional provider batches, default contract validation, ownership
metadata, built-in daemon integration and external consumer recipe.
Existing low-level registration remains supported. Maintainer confirmed
ALL CHECKS PASSED; CI 48096192763 last observed 7/8 successful.
E2b1 implements session-local nested composite recipes, dependency and
structural expansion limits, owned registry snapshots, JSON and direct
applied target forwarding. Expected counts 82 macOS / 88 ALSA Linux.
E2b1 local macOS checks passed after e41884a test-name correction;
CI 48101986508 all eight jobs passed.
E2a macOS Release CI cancelled, not failed; local Release passed.
E2b2 adds declarative polyphony on local graph templates,
shared parameter translation, direct voice graph population and
expanded voice/reserve accounting. Expected 83 macOS / 89 ALSA Linux
CTest entries. Maintainer confirmed ALL CHECKS PASSED for 55f8bcf.
Closing review adds unused-template candidate compilation, public
polyphonic JSON example and daemon null/HTTP regression tests. Expected
85 macOS / 91 ALSA Linux CTest entries after review. Maintainer
confirmed ALL CHECKS PASSED on macOS Debug/Release, Python and Node
validation sequence; detailed transcript not supplied. All eight jobs
in CI 48105093114 passed on 34d851c, verified 2026-12-08. E2b accepted.
Linux local/native tests deferred; Linux CI required.
E2c1 adds explicit node input capabilities and setup-side propagation
through graph/composite boundaries, resolved module/session metadata,
and generic HTTP queue discovery. Parameter descriptors/exposures
remain authoritative; raw MIDI is opt-in. Unknown queues advertise
neither capability and have no HTTP producer. Fan-out requires every
direct receiver to support MIDI. Mixed capability is representable;
the serialized control owner remains the only queue producer.
No session schema change, new CTest entries, or new RT behavior.
Expected 85 macOS / 91 ALSA Linux tests. Maintainer confirmed ALL CHECKS
PASSED on a3c2213; CI 48112620107 all eight jobs successful after retry.
E2c1 accepted. E2c2a adds startup CLI native MIDI binding with an exclusive
producer per MIDI-only queue, virtual control on other queues, discovery,
and native stop-before-audio lifetime. Expected 86 macOS / 92 ALSA Linux
CTest entries. A namespace typo in the new test was corrected on 3ec5751.
Maintainer confirmed all macOS checks and physical MIDI playback of the
JSON polyphonic session. CI 48118767161: seven jobs successful; macOS
Release still queued at candidate preparation. E2c2b adds opt-in merge
of service and native producers through separate SPSC queues, ordered by
absolute frame, source registration and FIFO. No new CTest entries;
extended ingress and session source regressions. Local and CI validation
pending. No dynamic binding, hotplug or per-client note ownership.
E2c3 advertised emergency operations and coherent applied snapshots remain
pending.
Main unchanged. Resume on develop; no new native hardware tests required
unless specifically available.
Verify local tests and CI before advancing. Keep local safety stash from interrupted Dropbox
fast-forward until its contents are independently audited; do not pop.

## Historical evidence

The complete earlier checkpoint text is preserved in
[history/STATUS-through-2026-12-07.md](history/STATUS-through-2026-12-07.md).
This checkpoint and ROADMAP.md take precedence over historical entries.
