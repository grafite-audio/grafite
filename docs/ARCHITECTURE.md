# GRAFITE architecture

GRAFITE is a general-purpose C++20 framework for real-time and offline
audio/DSP processing. The same portable graph and event model supports
effects, instruments, mixers, loopers and analysis. Applications are
compositions and consumers, not core special cases.

This page is the architectural overview. Current technical contracts live
in the linked subsystem references; decisions, planning and evidence
are separate. See [documentation index](INDEX.md),
[glossary](GLOSSARY.md), [roadmap](ROADMAP.md) and [checkpoint](STATUS.md).

## Invariants

- Separate DSP, execution orchestration, external I/O and application control.
- Audio and discrete events share a sample timeline, not a payload type.
- Validate, resolve, allocate and prepare off the real-time path.
- No allocation/free, blocking locks, exceptions, logging, structural
  mutation or file/network I/O during prepared processing.
- Explicit ownership and borrowed lifetimes; one producer per SPSC,
  one serial processing owner, no concurrent mutable DSP inspection.
- Keep physical devices, graphs, domains and threads distinct.
- Preserve the instantaneous processing DAG; explicit domain-boundary
  delay may transport only prior samples across the block boundary.
- Deterministic reference execution, bounded operations and measured
  validation; no hard real-time or physical-latency claim from design alone.

## Levels and dependencies

Solid arrows represent build/use dependencies, not audio flow. Dashed
protocol edges represent runtime communication, not link dependencies.

```mermaid
flowchart TD
    Synth[grafite_synth standalone] --> Common[Internal service support]
    Daemon[grafited] --> Common
    Daemon --> Session[Session / catalog]
    Synth --> Runtime[RuntimeHost / builders]
    Common --> Runtime
    Session --> Runtime
    Synth --> Backend[Native / file backends]
    Daemon --> Backend
    Backend --> IO[Portable IO contracts]
    Runtime --> IO
    Runtime --> Core[Core / DSP / events]
    IO --> Core
    CppApp[C++ application] --> CppSDK[grafite::client]
    PyApp[Python application] --> PySDK[grafite_client]
    CppSDK -. HTTP v2 .-> Daemon
    PySDK -. HTTP v2 .-> Daemon
```

The package exposes header-only grafite::core and a static setup-side
grafite::session codec/migration target depending publicly on core.
Core-only applications do not link the archive. Independent clients
use the optional static grafite::client or the pure Python SDK; neither
requires the DSP core or session codec. See the
[packaging reference](architecture/extensions.md) and
[client guide](guides/client.md).

Core must not depend on native backends, service transport, daemon,
client SDK or UI. Standalone and orchestrated clients are independent
application models. Central hosting gives a unified routing/scheduling
view, not fault isolation or guaranteed speedup.

## From session to audio

```mermaid
flowchart TD
    JSON[Trusted local session JSON] --> Decode[deserialize_session]
    Decode --> Definition[SessionDefinition]
    Definition --> Builder[SessionBuilder]
    Catalog[ModuleCatalog and contracts] --> Builder
    Builder --> Recipes[Typed graph and voice recipes]
    Recipes --> RuntimeBuilder
    RuntimeBuilder --> Host[RuntimeHost]
    Host --> Domain[ExecutionDomain and compiled graphs]
    Driver[Backend / RuntimeSession] --> Host
    Domain --> Output[Logical audio output buses]
```

All file parsing, symbolic lookup, provider registration and candidate
preparation take place on the setup/control side. Runtime owns fixed
compiled topology and the driver invokes bounded processing.

## Command flow and publication

The generic daemon's control owner and processing owner exchange
bounded events, emergency requests and snapshots. Solid arrows
show signal/event/data flow and processing order; dashed arrows
show command, clock and state-publication relationships.

```mermaid
flowchart TD
    Client[Local client SDK] --> HTTP[Authenticated loopback HTTP v2]
    HTTP --> Owner[SessionControl / serialized service owner]
    Owner --- Ledger[Bounded CommandLedger]
    Owner --> Q0[Primary SPSC queue]
    Native1[Native MIDI source] --> Q1[Dedicated SPSC queue]
    Native2[Other native source] --> Q2[Dedicated SPSC queue]
    Clock[ProcessingClock] -. timestamp mapping .-> Owner
    Clock -. timestamp mapping .-> Native1
    Clock -. timestamp mapping .-> Native2
    Owner -. cancel request .-> Cancel[Cancel MIDI-only prefixes]
    Owner -. Panic request .-> Panic[Explicit module all sound off]
    Owner -. mute or unmute request .-> Mute[Final output gate]
    subgraph Processing[Processing owner - valid nonzero block]
        Cancel --> Panic
        Panic --> Merge[EventIngress bounded merge]
        Merge --> DSP[Compiled graphs / DSP]
        DSP --> Applied[SessionAppliedState]
        Applied --> Meter[Raw meter]
        Applied -. optional null-only tap .-> Capture[Bounded raw capture]
        Meter --> Protect[Optional output protection]
        Protect --> Mute
    end
    Q0 --> Merge
    Q1 --> Merge
    Q2 --> Merge
    Cancel -. captured prefixes .-> Q0
    Cancel -. captured prefixes .-> Q1
    Cancel -. captured prefixes .-> Q2
    Panic -. prepared target .-> DSP
    Applied -. periodic scalar targets .-> Snapshot[LatestSnapshot]
    DSP -. supported node state .-> Snapshot
    Snapshot --> Owner
    Cancel -. completion after DSP block .-> Owner
    Panic -. completion after DSP block .-> Owner
    Mute -. completion after output block .-> Owner
    Mute --> Backend[Audio backend]
    Owner --> Client
```

Cancellation and Panic are separate pre-block operations, not
stages traversed by audio samples. Cancellation is restricted to
MIDI-only logical inputs and independent captured prefixes; new
arrivals may survive. Panic requires an explicit module capability.
Host mute operates on all output buses after raw metering and optional
protection, without stopping DSP. These operations do not form an
atomic global transaction.

Separate queues are required for independent producers; the primary
queue can serve MIDI and parameter adapters on the same owner.
Generic applied scalar targets are captured after DSP on a bounded
sample-domain cadence; specialized node snapshots remain optional.
Requested, applied and effective values are distinct. All live DSP reads
use published snapshots on the control owner. The optional diagnostic
capture retains raw logical output samples before protection and mute,
and exports only after the driver stops. The command ledger retains
admission outcomes, not DSP execution acknowledgements. See
[events and control](architecture/events-and-control.md) and
[service contracts](architecture/services-and-applications.md).

## Subsystem references

| Reference | Scope |
| --- | --- |
| [Core](architecture/core.md) | Node/graph/engine, buffers, event boundaries, composites |
| [Runtime](architecture/runtime.md) | Domains, routing, builders, host/driver lifecycle |
| [Events and control](architecture/events-and-control.md) | SPSC, clocks, scheduling, parameters, capabilities, snapshots |
| [DSP](architecture/dsp.md) | Signal operators, controllers, voice lifecycle and mix |
| [Backends](architecture/backends.md) | Audio and MIDI I/O, timing and lifetime |
| [Sessions](architecture/session.md) | Persistent identity, templates, presets and applied state |
| [Services and applications](architecture/services-and-applications.md) | Generic daemon, standalone synth, HTTP and diagnostics |
| [Extensions](architecture/extensions.md) | Registry, catalog, dependencies, packaging |

See [decisions](decisions/README.md) for rationale and limitations,
[history](history/2026-12-08-pre-consolidation/MANIFEST.md) for the exact
pre-consolidation documents and [migration map](history/2026-12-08-documentation-map.md)
for their section destinations.
