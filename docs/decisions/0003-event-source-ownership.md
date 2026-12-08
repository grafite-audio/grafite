# ADR 0003 — Event source ownership and arbitration

Status: accepted direction and implemented design.

Context: native MIDI and service requests may control one graph input.
Decision: one producer per SPSC; additional sources get independent
queues. Consumer captures bounded prefixes and merges absolute frames,
source registration priority and FIFO. Service first, then ascending
native index in daemon policy. Explicit exclusive and merged startup
bindings; preserve single-source path.

Alternatives: multiple native callbacks writing same SPSC, MPSC by
default, control-thread polling merge. Rejected: invalid ownership or
extra contention/scheduling latency without demonstrated need.

Consequences: independent watermarks, no global atomic publication or
per-source note identity, explicit drops/late counters and conservative
limits. Benchmark before tuning; semantic emergency and note ownership
are separate. See [events](../architecture/events-and-control.md).
