# Development checkpoint

Updated: 2026-12-08. This is the single rolling acceptance record.
See [ROADMAP](ROADMAP.md) for future scope and [index](INDEX.md)
for current contracts.

| Item | Value |
| --- | --- |
| Repository | grafite-audio/grafite |
| Software baseline | E2c2b `76b2a01`; documentation integrated at `9e0df30` |
| main | `5e432fe`, unchanged |
| Latest maintainer-validated software | E2c2b `76b2a01`: compilation and tests passed on macOS |
| Latest complete successful software CI | E2c2a `3ec5751`, [48118767161](https://github.com/grafite-audio/grafite/actions/runs/48118767161), all eight jobs successful after retry |
| E2c2b CI | [48125171013](https://github.com/grafite-audio/grafite/actions/runs/48125171013), seven jobs successful including macOS Debug; macOS Release retry in progress at last inspection |
| Documentation consolidation | Accepted by maintainer and integrated into develop |
| E2c3a candidate | feature/e2c3a-host-mute; awaiting local/CI validation |
| Next gate | Close E2c2b CI; validate E2c3a candidate before integration |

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
  Fast-forward integrated to develop; CI retry requested as recorded above.
  Expected CTest counts 86 macOS / 92 ALSA Linux with optional
  daemon/synth/Python/Node targets enabled. No complete local transcript.
- Review 4: maintainer approved documentation consolidation before
  next functional increment, and agreed priority for host emergency,
  automatic local authentication/discovery, contract/schema stabilization
  and formal control before SDK. Full review text archived; disposition
  in [review assessment](reviews/2026-12-08-REVIEW-4-ASSESSMENT.md).

## E2c3a candidate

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
GCC and Clang at -O0 and -O2 (not a full repository build). Full local
and CI acceptance still pending.
The candidate must not advance develop until preceding and current
software gates are satisfied. No native test claim.

## Outstanding checks and constraints

- No physical multi-source merge acceptance or benchmark yet; no
  per-source MIDI note ownership or automatic hotplug.
- Final native Linux MIDI/daemon acceptance, direct PCM/buffer tuning,
  independent hardware clocks and measured physical latency are deferred.
  Linux software CI remains required. Hardware is not covered by CI.
- Optional RTSan/fuzzing and broader numerical/allocation coverage
  remain separate tasks; do not infer deadline certification from sanitizers.
- Candidate host mute is not generic module Panic, cancellation or live
  applied parameter state; those capabilities are not implemented yet.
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
