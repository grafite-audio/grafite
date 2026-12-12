# GRAFITE contributor instructions

Read [docs/STATUS.md](docs/STATUS.md) for the current gate,
[docs/ROADMAP.md](docs/ROADMAP.md) for the next milestone, and
[docs/INDEX.md](docs/INDEX.md) for the relevant contract.
Use [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) for workflow, coding
conventions and test commands. Read actual source/tests at current HEAD;
historical snapshots are evidence, not current requirements.

- Develop directly on develop by default. Use a dedicated branch only
  for a substantial refactor, incompatible change, experiment or parallel
  milestone when isolation is justified.
  Never force-push, rewrite history, merge main, release/tag, discard
  local changes or pop/delete the safety stash without authorization.
- Minimize mandatory third-party dependencies. Require a demonstrable
  correctness, security, performance, portability or sustainability benefit;
  isolate optional dependencies behind private implementation boundaries.
- Group coherent changes and tests; preserve public contracts unless
  a deliberate change is agreed. Use English code and documentation.
- Keep setup, processing ownership and lifetime explicit. Do not add
  allocation, blocking, file/network I/O, logging or structural
  mutation to the prepared DSP path. One producer per SPSC queue.
- Use always-active test checks in Debug and Release. Run full
  software checks, diff whitespace check, relevant focused tests,
  and record CI and local/hardware evidence separately. Never
  claim unrun tests passed. Keep local reports and logs in the ignored
  develop/output/ directory, not the home directory.
- Update the authoritative contract when behavior changes; record
  validation once in STATUS and archive closed milestones. Avoid
  duplicating milestone narratives across docs. Add ADRs only for
  durable significant decisions. Preserve technical history.
