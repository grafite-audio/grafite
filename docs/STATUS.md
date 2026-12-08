# Development checkpoint

Updated: 2026-12-08. This is the single rolling acceptance record.
See [ROADMAP](ROADMAP.md) for future scope and [index](INDEX.md)
for current contracts.

| Item | Value |
| --- | --- |
| Repository | grafite-audio/grafite |
| Software branch | develop, `76b2a01` |
| main | `5e432fe`, unchanged |
| Latest maintainer-validated software | E2c2b `76b2a01`: compilation and tests passed on macOS |
| Latest complete successful software CI | E2c2a `3ec5751`, [48118767161](https://github.com/grafite-audio/grafite/actions/runs/48118767161), all eight jobs successful after retry |
| E2c2b CI | [48125171013](https://github.com/grafite-audio/grafite/actions/runs/48125171013), six Linux jobs successful, two macOS jobs queued at last inspection |
| Documentation candidate | docs/architecture-consolidation, based on `76b2a01` |
| Next gate | Complete software CI and review documentation-only candidate; then emergency control and applied state |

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
  Fast-forward integrated to develop; CI running as recorded above.
  Expected CTest counts 86 macOS / 92 ALSA Linux with optional
  daemon/synth/Python/Node targets enabled. No complete local transcript.
- Review 4: maintainer approved documentation consolidation before
  next functional increment, and agreed priority for host emergency,
  automatic local authentication/discovery, contract/schema stabilization
  and formal control before SDK. Full review text archived; disposition
  in [review assessment](reviews/2026-12-08-REVIEW-4-ASSESSMENT.md).

## Outstanding checks and constraints

- No physical multi-source merge acceptance or benchmark yet; no
  per-source MIDI note ownership or automatic hotplug.
- Final native Linux MIDI/daemon acceptance, direct PCM/buffer tuning,
  independent hardware clocks and measured physical latency are deferred.
  Linux software CI remains required. Hardware is not covered by CI.
- Optional RTSan/fuzzing and broader numerical/allocation coverage
  remain separate tasks; do not infer deadline certification from sanitizers.
- Do not claim generic host emergency or generic live applied state yet.
- Keep the local safety stash from the interrupted Dropbox fast-forward
  until independently audited; do not pop, delete or apply it.
- Do not synchronize main, publish releases/tags or rewrite history
  without explicit authorization.

## Historical evidence

The full pre-consolidation [STATUS](history/2026-12-08-pre-consolidation/docs/STATUS.md)
and [manifest](history/2026-12-08-pre-consolidation/MANIFEST.md)
preserve earlier acceptance, failures and CI references exactly.
See also [prior checkpoint](history/STATUS-through-2026-12-07.md)
and the [previous assessment](reviews/2026-12-07-ASSESSMENT.md).
Once a milestone closes, archive the evidence here or under history;
never copy run IDs into ROADMAP or current architecture.
