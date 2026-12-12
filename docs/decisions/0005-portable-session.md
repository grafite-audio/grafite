# ADR 0005 — Portable configuration and local policy

Status: accepted direction; current prototype formats remain evolving.

Context: persistent application configuration must not depend on one
prepared graph's runtime IDs, devices or credentials. Decision: session
defines symbolic topology and sparse initial targets; preset defines
sparse graph-local compatible parameter values; native device selection,
MIDI source binding and credentials are local service policy. Transient
DSP state and queued events are not persisted. Build fresh validated
candidates before stopped replacement.

Alternatives: serializing mutable graph memory, native IDs or credentials
with session; automatic live mutation during load. Rejected for portability,
safety and lifecycle reasons.

Consequences: separate schema, provider, contract, protocol and future
ABI versions. Schema 2 introduces compact symbolic JSON, major.minor
module versions with explicit provider compatibility, and a named
voice contract. Machine-local host configuration and protected runtime
descriptor remain separate. The schema is experimental until migration
and stabilization gates are complete; no stable ABI is implied. See [session](../architecture/session.md) and [roadmap](../ROADMAP.md).
