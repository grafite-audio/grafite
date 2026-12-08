# ADR 0002 — Independent application models

Status: accepted direction (2026-12-08, consolidation).

Context: reusable GRAFITE processing can be embedded or centrally hosted.
Decision: retain independent standalone and orchestrated models; neither
must implement the other. Standalone owns processing domain, I/O and
lifecycle. Orchestrated app owns UI, application logic and definitions;
grafited owns prepared graphs, devices, clocks, routing and arbitration.
DSP module providers are a distinct extension role.

Alternatives: mandatory daemon for all applications, mandatory dual-mode
synth, distributed audio IPC for each synchronous graph edge. Rejected:
unnecessary dependency and/or scheduling/buffering costs. Central
execution shares CPU/memory/fault fate and is not intrinsically faster.

Consequences: standalone remains independently usable; future clients
need no DSP headers; synchronous same-domain routing stays inside host.
No requirement to convert grafite_synth to a daemon client. Repository
extraction follows stable dependency and packaging boundaries. Client
disconnect is not automatically daemon shutdown or graph deletion.
See [extensions](../architecture/extensions.md) and [roadmap](../ROADMAP.md).
