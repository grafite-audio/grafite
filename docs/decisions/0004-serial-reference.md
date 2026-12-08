# ADR 0004 — Serial reference and future multicore execution

Status: accepted direction (2026-12-07); parallel executor not implemented.

Context: scalability across embedded single-core and multicore systems
is an objective; control/I/O concurrency is not parallel DSP, SIMD is
separate. Decision: preserve serial deterministic reference and explicit
dependency/ownership structure, then profile before introducing bounded
parallel scheduling. Independent domain graphs, independent voice
groups and coarse branches are candidates in that order.

Alternatives: immediate pool per graph/plugin, concurrent accumulation
into shared fan-in, mandatory parallel policy. Rejected for overhead,
nondeterministic reduction and deadline/lifetime risks.

Constraints: preallocate task storage and worker resources, no nested
competing pools, thread creation, allocation, I/O, unbounded waits or
destruction on audio path. Shared executor/worker budget, explicit
dependencies, state ownership and RT OS scheduling design. Preserve
same-block dependencies, timeline, event order and canonical contributor
reduction. Buffer liveness must respect concurrent lifetimes. Establish
numerical equivalence and benchmark realistic 32/64/128/256/512 frame
blocks, tails/deadline misses/XRUNs and coordination overhead against
serial. Offline scheduling may differ without DSP semantic change.
Default parallel policy remains open.
