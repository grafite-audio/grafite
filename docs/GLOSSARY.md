# GRAFITE glossary

Definitions describe current terminology; planned terms are marked.

| Term | Layer | Meaning / reference |
| --- | --- | --- |
| Node | Core | Prepared DSP unit with typed ports; [core](architecture/core.md) |
| ProcessContext | Core | Block-local sample views, offsets and absolute position; [core](architecture/core.md) |
| Graph | Core | Setup-side owned topology consumed by compilation; [core](architecture/core.md) |
| CompiledGraph | Core | Prepared node execution order, storage and bindings; [core](architecture/core.md) |
| CompositeNode | Core | Node encapsulating a prepared child graph; [core](architecture/core.md) |
| Engine | Core | Single-graph compatibility/execution facade; [runtime](architecture/runtime.md) |
| ExecutionDomain | Runtime | Fixed graph membership, serial shared timeline and intergraph audio routing; [runtime](architecture/runtime.md) |
| ProcessSpec | Core | Sample rate, maximum frames per block and event capacity per port; [core](architecture/core.md) |
| Definition | Setup | Typed reusable recipe, not live DSP state; [runtime](architecture/runtime.md) |
| Binding | Setup/runtime | Resolved address or association of an endpoint with bus/source; [runtime](architecture/runtime.md) |
| RuntimeHost | Runtime | Owner of domain, processing clock, ingress and adapter; [runtime](architecture/runtime.md) |
| RuntimeSession | Runtime | Scoped one-shot driver lifetime, not a persistent configuration; [runtime](architecture/runtime.md) |
| SessionDefinition | Session | Portable symbolic topology and initial parameter targets; [session](architecture/session.md) |
| Template | Session | Session-local reusable composite/voice recipe; [session](architecture/session.md) |
| Preset | Session | Sparse graph-local compatible scalar target configuration; [session](architecture/session.md) |
| Registry | Setup | Typed constructor descriptors and node factories; [extensions](architecture/extensions.md) |
| Contract | Session | Versioned symbolic port names and semantic compatibility of module type; [extensions](architecture/extensions.md) |
| Provider | Session | Named owner of qualified module keys and registrations; [extensions](architecture/extensions.md) |
| Catalog | Session | Coordinated registration of factories, descriptors and contracts; [extensions](architecture/extensions.md) |
| Capability | Control | Explicit supported event family/operation, not inferred from port name; [events](architecture/events-and-control.md) |
| SPSC | Concurrency | Single-producer/single-consumer ownership contract; [events](architecture/events-and-control.md) |
| Queue | Event | Fixed-capacity absolute-frame event ring; distinct from graph event buffer; [events](architecture/events-and-control.md) |
| Source | Event | Independent producer identity/ownership, native or service; [events](architecture/events-and-control.md) |
| EventIngress | IO | Owns scheduled queues and fills graph input buffers immediately before DSP; [events](architecture/events-and-control.md) |
| ProcessingClock | IO | Bounded observation of monotonic processing time and DSP frame; not DAC time; [events](architecture/events-and-control.md) |
| Render batch | IO | One driver render request, possibly split into DSP subblocks sharing one clock anchor; [events](architecture/events-and-control.md) |
| Lead | Control | Explicit scheduling lookahead in DSP frames, not physical latency; [events](architecture/events-and-control.md) |
| Late / dropped | Event | Before block start / due but exceeding destination capacity; [events](architecture/events-and-control.md) |
| Requested target | Service | Last accepted requested scalar target; not proof of delivery; [services](architecture/services-and-applications.md) |
| Applied target | DSP | Authoritative receiver setting after event application; distinct from effective smoothed value; [session](architecture/session.md) |
| LatestSnapshot | Control | SPSC latest-value publication with stable reader front; may skip states; [events](architecture/events-and-control.md) |
| Voice completion | DSP | Explicit synchronous silent-until-reset release criterion, not instantaneous zero; [DSP](architecture/dsp.md) |
| Panic | Application | Declared emergency operation with specific resource semantics; [services](architecture/services-and-applications.md) |
| Generation | Planned control | Epoch of live identity/clock, used to reject stale handles; [ADR 0006](decisions/0006-extension-boundaries.md) |
| Host configuration | Planned setup | Persistent local device and service policy, separate from portable session; [roadmap](ROADMAP.md) |
| Runtime descriptor | Planned discovery | Protected ephemeral per-instance endpoint and credential; [roadmap](ROADMAP.md) |
