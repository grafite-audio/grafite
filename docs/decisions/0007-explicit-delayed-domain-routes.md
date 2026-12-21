# ADR 0007 — Explicit delayed domain routes

Status: accepted direction (2026-12-21); typed routing precedes session
declaration and instrument feedback.

Context: a synthesizer may need a controllable return from its output to
an earlier processing stage. This is a general audio routing problem,
not a reason to allow arbitrary cyclic execution or couple DSP nodes
to physical capture.

Decision: keep instantaneous dependencies acyclic, and represent
delayed transfers explicitly at graph boundaries. A fixed integer delay
of at least the prepared maximum block size permits a read phase before
all graph execution and a write phase after it. The serial executor
retains one call per graph per block on the shared timeline. Actual
block partition does not change the sample delay. Prepare finite
history and scratch storage at construction; reject invalid or excessive
routes. Keep external bus ownership and deterministic fan-in. Reset
clears history. No new threads, live graph mutation or device dependency.

Alternatives: a normal delay node inside a DAG cannot alone close a
feedback loop. Automatically delaying arbitrary cycles would obscure
latency, ownership and execution order. Using the preceding callback
buffer would make the delay dependent on callback partition. Supporting
shorter delays would require sub-block scheduling or a different DSP
abstraction; neither is needed for this increment.

Consequences: graph-boundary ports must expose the intended return and
source; the explicit delay limits admissible maximum block size. The
route carries raw audio and guarantees neither contraction nor acoustic
safety. Gain staging, protection, default-off control and complete
feedback-loop characterization belong to its users. Session declaration
and the shipped instrument remain separate increments. See the
[runtime contract](../architecture/runtime.md) for precise limits.
