# Development checkpoint

Updated: 2026-12-08. This is the single rolling acceptance record.
See [ROADMAP](ROADMAP.md) for future scope and [index](INDEX.md)
for current contracts.

| Item | Value |
| --- | --- |
| Repository | grafite-audio/grafite |
| Software baseline | E2c4a `15050b3`, on develop |
| main | `5e432fe`, unchanged |
| Latest maintainer-validated software | E2c4a `15050b3`: all tests passed and automatic discovery manually confirmed on macOS |
| Latest complete successful software CI | E2c3c `356c0cf`, [48148502212](https://github.com/grafite-audio/grafite/actions/runs/48148502212), all eight jobs successful |
| E2c3a CI | [48140785082](https://github.com/grafite-audio/grafite/actions/runs/48140785082), seven successful jobs; macOS Release cancelled, not failed |
| Documentation consolidation | Accepted by maintainer and integrated into develop |
| E2c4a CI | [48150704762](https://github.com/grafite-audio/grafite/actions/runs/48150704762), six Linux jobs successful; macOS pending at last inspection |
| Current increment | E2c4b: machine-local host configuration and MIDI selection; awaiting validation |
| Next gate | Close E2c4 and stop before session/contract stabilization |

## Current acceptance evidence

- E2c1: maintainer checks passed, CI 48112620107 all eight successful.
- E2c2a: namespace correction `3ec5751`; maintainer confirmed
  compilation, full local checks and physical MIDI playback of the
  eight-voice entirely JSON-defined polyphonic session. Independent
  review reports Linux GCC 13 Debug 86/86 on the same commit, not a
  reproduction by the assistant. CI 48118767161 completed all eight
  jobs after retry of cancelled macOS Release.
- E2c2b: shared ingress candidate `76b2a01`; maintainer confirmed
  compilation and tests passed, including full requested local
  sequence. Dedicated physical simultaneous native/HTTP verification
  not confirmed; user reported credential workflow friction.
  Fast-forward integrated to develop; CI completed all eight jobs.
  Expected CTest counts 86 macOS / 92 ALSA Linux with optional
  daemon/synth/Python/Node targets enabled. No complete local transcript.
- Review 4: maintainer approved documentation consolidation before
  next functional increment, and agreed priority for host emergency,
  automatic local authentication/discovery, contract/schema stabilization
  and formal control before SDK. Full review text archived; disposition
  in [review assessment](reviews/2026-12-08-REVIEW-4-ASSESSMENT.md).

## E2c3a acceptance

Final host-wide mute decorator in generic grafited, independent of
event queues, graph capabilities and optional output protection.
Five-ms sample-domain ramp, latched silence, explicit unmute and
generation-based completion. Upstream graph and raw meter continue.
Added output_mute test and extended session_sources and HTTP
integration; targeted TSan includes output_mute. Expected counts
87 macOS / 93 ALSA Linux. Initial macOS build succeeded; 84/87
CTest passed, with failures in output_mute and both generic HTTP tests.
The HTTP tests used the launch command list instead of the mute request
ID. The concurrent mute test incorrectly required the entire final
ramp block to be silent. Both test expectations are corrected; the
original concurrent failure was reproduced in a standalone reduced
Linux harness, and its corrected version passed 50 runs each with
GCC and Clang at -O0 and -O2 (not a full repository build). Maintainer
confirmed ALL CHECKS PASSED after correction c4c1150; integrated by
fast-forward to trigger CI. Seven CI jobs succeeded, including both
sanitizer jobs; macOS Release was cancelled. No native test claim.

## E2c3b acceptance

Explicit prepared Node emergency capability and narrow runtime handle,
scoped module Panic and MIDI-only logical queue cancellation. The
session_sources and HTTP tests are extended; targeted TSan includes
session_sources (concurrent cancellation accounting); counts unchanged
87 macOS / 93 ALSA Linux (expected complete configurations).
Maintainer confirmed all local tests and checks passed on 55c418d.
Integrated with the revised direct-develop policy. All eight CI jobs
successful. No native test claim.

## E2c3c acceptance

Prepared read-only parameter target handles, bounded composite receiver
binding, generic fixed-shape session applied-state snapshot (first block,
then at least 50 ms of processing frames), additive HTTP fields and
unchanged stopped save. Expanded exposed scalar target limit 2048.
Extended runtime_host, session_sources (already in TSan) and mono/poly
HTTP tests. Expected CTest counts unchanged 87 macOS / 93 ALSA Linux.
Maintainer confirmed ALL CHECKS PASSED on 356c0cf. All eight CI jobs
successful.
Branch cleanup verified remotely: only main and develop remain.

## E2c4a local acceptance

Shared POSIX automatic random credentials, private per-instance locked
runtime descriptors, discovery and selection by standard-library client,
explicit legacy mode without published token. Browser bootstrap and
machine-local configuration remain pending. Added grafited_discovery
and grafite_synth_discovery; expected full CTest counts 89 macOS /
95 ALSA Linux. Maintainer confirmed tests passed and manual automatic
authentication worked after rebuilding the Release binary. CI pending
as above.

## E2c4b implementation awaiting validation

Explicit grafite.host v1 configuration, CLI precedence, requested ALSA
PCM sizes, native MIDI selectors (CoreMIDI UID, exact name or explicit
index), one enumeration snapshot for daemon selector bindings. Shared
parser for both services; no secrets or topology. Added host_config and
extended both discovery integrations. Expected 90 macOS / 96 ALSA Linux
CTest. No compilation or hardware test claimed by assistant. CoreAudio
output device remains system default; explicit hardware device/buffer
selection, browser bootstrap and Windows validation deferred. Stop after
local and CI acceptance of this cycle before starting session/contract
stabilization.

## Branch policy clarification

Ordinary sequential increments now use develop directly, with dedicated
branches reserved for substantial isolation needs. A cancelled runner
is not an acceptance result. Local full acceptance permits integration
of E2c3b despite the cancelled macOS Release job on its ancestor;
the next full matrix must cover the combined state. Main stays at the
previous validated checkpoint. See DEVELOPMENT and AGENTS.

## Outstanding checks and constraints

- No physical multi-source merge acceptance or benchmark yet; no
  per-source MIDI note ownership or automatic hotplug.
- Final native Linux MIDI/daemon acceptance, direct PCM/buffer tuning,
  independent hardware clocks and measured physical latency are deferred.
  Linux software CI remains required. Hardware is not covered by CI.
- Optional RTSan/fuzzing and broader numerical/allocation coverage
  remain separate tasks; do not infer deadline certification from sanitizers.
- Graph/global Panic, atomic cross-resource operations, source admission
  freeze and per-command applied acknowledgements remain pending.
- Keep the local safety stash from the interrupted Dropbox fast-forward
  until independently audited; do not pop, delete or apply it.
- Do not synchronize main, publish releases/tags or rewrite history
  without explicit authorization.

## Documentation consolidation checks

- Exact original blob identities verified for all eight archived documents;
  the migration map covers every original line interval without gaps.
- Active Markdown relative link destinations verified against the candidate
  tree, including the linked JSON examples and earlier checkpoint/review.
  Fenced blocks balanced; no trailing whitespace in the new active pages.
  Historical copies are intentionally untouched: their old relative links
  are not rewritten. Use immutable source links in the archive manifest.
- Selected source contracts cross-checked (build options, session limits,
  event-source ownership and capacity); no software source changes.
  This is not a proof of semantic equivalence for every sentence. Review
  current reference prose during future maintenance; whole-tree inbound
  links and rendered Mermaid diagrams have not been independently audited.
- No separate build or native trial for the documentation-only candidate;
  software acceptance remains tied to the shared-ingress baseline above.

## Historical evidence

The full pre-consolidation [STATUS](history/2026-12-08-pre-consolidation/docs/STATUS.md)
and [manifest](history/2026-12-08-pre-consolidation/MANIFEST.md)
preserve earlier acceptance, failures and CI references exactly.
See also [prior checkpoint](history/STATUS-through-2026-12-07.md)
and the [previous assessment](reviews/2026-12-07-ASSESSMENT.md).
Once a milestone closes, archive the evidence here or under history;
never copy run IDs into ROADMAP or current architecture.
