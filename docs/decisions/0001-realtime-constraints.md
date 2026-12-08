# ADR 0001 — Prepared real-time execution

Status: accepted (existing architecture, consolidated 2026-12-08).

Context: one reusable portable DSP core serves live and offline drivers.
Decision: prepare storage, validate topology, resolve names and bind
buffers outside the processing path; one processing owner, explicit
lifetime and bounded event/control mechanisms. No allocation/free,
blocking, network/file I/O, logging or structural mutation during
prepared execution. Explicit RT reset is stronger than noexcept.
Reject implicit extra buffering and shared mutable control memory.

Alternatives: dynamic graph lookup/allocation in callbacks, direct UI
mutation, generic inferred RT capability. Rejected for unpredictable
latency, ownership and safety.

Consequences: graph and driver lifetimes must be explicit, state copied
or published, live changes need prepared plans and safe retirement.
Validation includes Debug/Release, numerical/event tests, sanitizer
and allocation instrumentation; none proves physical deadlines.
Current contract: [architecture](../ARCHITECTURE.md).
