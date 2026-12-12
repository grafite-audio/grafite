# Development checkpoint

Updated: 2026-12-12. Single rolling acceptance record. See
[ROADMAP](ROADMAP.md) for next work, [index](INDEX.md) for current
contracts and [closeout archive](history/2026-12-08-e2c4-closeout/MANIFEST.md)
for detailed E2c1–E2c4 evidence.

| Item | Value |
| --- | --- |
| Repository | grafite-audio/grafite |
| Validated software baseline | S4 `28404a76` on feature/session-contract-stabilization; maintainer confirms full local gate passed |
| main | `d11b3fb0`; authorized fast-forward completed on 2026-12-12 |
| Latest complete successful software CI | S4 `28404a76`, [48953427489](https://github.com/grafite-audio/grafite/actions/runs/48953427489), all eight jobs successful |
| Closing software CI | [48153552269](https://github.com/grafite-audio/grafite/actions/runs/48153552269), 7/8 successful; macOS Release cancelled; superseded by complete closeout CI |
| Branch policy | Ordinary increments directly on develop; main only by explicit authorization |
| Current gate | S0–S4 accepted; S5a compiled codec experiment pending validation and measurements |
| Next milestone | Session and module contract stabilization; S5 measured session-layer organization; S6 consolidation |

## Current acceptance

E2c4 closes the cycle covering explicit event capabilities, native and
shared ingress, host mute, scoped emergency/cancellation, generic
applied scalar snapshots, POSIX automatic local authentication and
machine-local host configuration. All local checks for the software
baseline are reported successful by the maintainer. Expected complete
CTest configurations: 90 macOS / 96 ALSA Linux. E2c4a manual discovery
also confirmed after rebuilding the Release binary. No fresh native
hardware or full local transcript claimed by the assistant. The complete closeout CI supersedes incomplete ancestor jobs. E2c3c
[48148502212](https://github.com/grafite-audio/grafite/actions/runs/48148502212)
passed 8/8; E2c4a [48150704762](https://github.com/grafite-audio/grafite/actions/runs/48150704762)
passed 7/8 with macOS Debug cancelled. On 2026-12-12, GitHub comparison
confirmed no changes after `0bfc72bc`, no divergence from main (39
commits ahead), and only Markdown changes after E2c4b. The subsequent acceptance record `d11b3fb0` also passed all eight jobs
and changed only Markdown. With maintainer authorization, main was
fast-forwarded to that exact commit; GitHub confirmed identical branch
heads immediately after promotion. No new local or hardware tests were
performed.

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
- No release/tag or history rewrite. Isolate incompatible stabilization
  work on one dedicated branch; main remains the accepted checkpoint.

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
cost; no SDK or ABI freeze before those decisions. The maintainer resumed on 2026-12-12 and authorized E2c4 promotion.
The maintainer accepted the design direction and supplied the S0
benchmark. S1 introduces versioned semantic module contracts; the maintainer
confirmed the full local gate and all eight CI jobs succeeded. S2 names
the existing voice interface and rejects unsupported references, also
for unused templates. S2 local gate and all eight CI jobs succeeded.
S3 switches the normal session and preset codecs to schema 2, converts
the shipped examples and integration fixtures, and adds regression
coverage. Schema 1 is rejected by the normal reader. S3 passed the full
local gate and all eight CI jobs after the zero-major diagnostic fix.
S4 adds explicit schema-1 conversion, a non-overwriting CLI, historical
fixtures and numerical/render equivalence regressions. The maintainer
confirmed the full local gate. S4 CI [48953427489](https://github.com/grafite-audio/grafite/actions/runs/48953427489)
passed all eight jobs.
Expected standalone CTest configurations: 92 macOS / 98 ALSA Linux
(tools enabled).

S5a is a reversible measured experiment: move the JSON codec and
migration implementations into one static grafite::session archive
depending on header-only grafite::core; keep SessionBuilder, typed
definitions, file helpers and DSP unchanged. Independent installed
and source consumers link the appropriate target. The package now
contains architecture-specific code, so remove ARCH_INDEPENDENT.
No final extraction decision until local/CI regression gates and
paired Release measurements against S4 are available.

## S0 build-cost baseline

Maintainer-supplied macOS ARM64 Release benchmark at `d11b3fb0`:
Mac17,8, 18 logical CPUs, 24 GiB RAM, Apple Clang 21.0.0, CMake 4.5.1,
four build jobs, fresh archived source tree, one run per measurement.

| Build | Wall s | User CPU s | System CPU s |
| --- | ---: | ---: | ---: |
| Clean | 33.79 | 120.11 | 8.90 |
| No-op | 0.97 | 1.13 | 2.13 |
| Touch session_json.hpp | 12.49 | 37.53 | 2.30 |
| Touch session_definition.hpp | 11.27 | 30.55 | 2.03 |

Binary sizes (bytes): grafited 1064504; grafite_synth 704080;
test_session_definition 900584; test_session_serialization 497112;
test_session_preset 918880; test_module_catalog 260736.
CTest 90/90, 43.73 s. This is measured baseline evidence, not proof of
the benefit of a static session library. Repeat comparable measurements
after the schema stabilization; retain header-only DSP.

## S5a comparison protocol

Use tools/benchmark_session_build.sh with S4 `28404a76` and the S5a
candidate, four parallel jobs, same machine/compiler/generator and
standalone Release settings. Two paired trials by default, order
reversed in the second trial. Compare clean build, no-op, public JSON
header touch, SessionDefinition header touch and private parser touch.
Record executable and static archive sizes separately; include a
clean rebuild of the same installed consumer target after relocation.
Full CTest runs verify both configurations. No performance claim until
measurements are supplied. S0 remains historical context, not a
controlled comparison with S5 because S1–S4 changed the workload.
