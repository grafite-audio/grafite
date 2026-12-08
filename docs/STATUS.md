# Development checkpoint

Updated: 2026-12-08. Single rolling acceptance record. See
[ROADMAP](ROADMAP.md) for next work, [index](INDEX.md) for current
contracts and [closeout archive](history/2026-12-08-e2c4-closeout/MANIFEST.md)
for detailed E2c1–E2c4 evidence.

| Item | Value |
| --- | --- |
| Repository | grafite-audio/grafite |
| Validated software baseline | E2c4b `89d94c2` (develop); maintainer confirms tests and validation passed on macOS |
| main | `5e432fe`; promotion pending complete applicable CI and explicit authorization |
| Latest complete successful software CI | E2c3c `356c0cf`, [48148502212](https://github.com/grafite-audio/grafite/actions/runs/48148502212), all eight jobs successful |
| Closing software CI | [48153552269](https://github.com/grafite-audio/grafite/actions/runs/48153552269), 7/8 successful; macos-latest / apple-clang / Release: queued |
| Branch policy | Ordinary increments directly on develop; main only by explicit authorization |
| Current gate | E2c4 locally accepted; documentation closeout, remaining CI pending |
| Next milestone | Session and module contract stabilization; **do not start until explicitly resumed** |

## Current acceptance

E2c4 closes the cycle covering explicit event capabilities, native and
shared ingress, host mute, scoped emergency/cancellation, generic
applied scalar snapshots, POSIX automatic local authentication and
machine-local host configuration. All local checks for the software
baseline are reported successful by the maintainer. Expected complete
CTest configurations: 90 macOS / 96 ALSA Linux. E2c4a manual discovery
also confirmed after rebuilding the Release binary. No fresh native
hardware or full local transcript claimed by the assistant. The
closing software matrix supersedes incomplete ancestor jobs once
fully successful. No software changes in the documentation closeout.

## Closing review

Focused source inspection of host configuration/CLI precedence,
MIDI selector binding, runtime descriptor permissions/lifetime,
discovery reader and existing regression coverage found no new
blocking regression within the documented trusted local model.
Not a full security or RT audit, independent build, or hardware trial.
The following limitations remain relevant:

- Discovery assumes same effective UID trust and a trusted parent
  local filesystem; no remote or per-process isolation. Stale
  descriptors are ignored, not automatically deleted. Browser
  bootstrap and Windows discovery/permission policy remain deferred.
- CoreAudio still uses the default output; explicit device/buffer
  selection, actual UID persistence, physical simultaneous native/
  service MIDI and negotiated ALSA sizes are not established by CI.
- Native Linux MIDI/daemon acceptance, independent hardware clocks,
  XRUN/latency and large-session snapshot performance remain deferred.
- Graph/global Panic, atomic cross-resource operations, admission
  freeze and per-command applied acknowledgements remain pending.
  Scoped emergency and mute are not an acoustic safety guarantee.
- Keep the local safety stash from the interrupted Dropbox
  fast-forward untouched until independently audited.
- No release/tag or history rewrite. Only main and develop remain.

## Documentation closeout

Restored the original planned target/dependency table in ADR 0006.
Updated dependency and command-flow diagrams, focused regression
matrix, build-directory convention, roadmap and service contracts.
Exact pre-closeout STATUS, DEVELOPMENT and ROADMAP blobs archived
with provenance. The original pre-consolidation archive remains
unchanged. No generated API reference yet; use source for exact type
names. Mermaid source checked structurally; rendered GitHub output
has not been independently inspected. See the archive for previous
documentation checks and detailed acceptance evidence.

## Resume

Read this checkpoint, AGENTS, ROADMAP, ADR 0006 and the relevant
session/extension reference, then inspect actual HEAD. The next
cycle addresses compact canonical session JSON, migration policy,
versioned module/voice contracts and measured session-layer build
cost; no SDK or ABI freeze before those decisions. Stop here until
the maintainer resumes.
