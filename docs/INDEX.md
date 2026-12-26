# GRAFITE documentation

Start with the [README](../README.md) for installation and examples.

| Purpose | Authoritative page |
| --- | --- |
| Overall architecture and diagrams | [ARCHITECTURE](ARCHITECTURE.md) |
| Node/graph/engine and composition | [Core](architecture/core.md) |
| Domains, routing, lifecycle | [Runtime](architecture/runtime.md) |
| Event timing, clocks and control | [Events and control](architecture/events-and-control.md) |
| DSP algorithms and voice semantics | [DSP](architecture/dsp.md) |
| Native and offline I/O | [Backends](architecture/backends.md) |
| Persistent definitions, templates and applied state | [Session](architecture/session.md) |
| Application/service ownership, transport and protection | [Services and applications](architecture/services-and-applications.md) |
| Versioned session control wire contract | [Control protocol](CONTROL_PROTOCOL.md) |
| Independent client SDK installation, examples and workflow | [Client guide](guides/client.md) |
| Public C++ client API | [C++ client reference](api/client-cpp.md) |
| Public Python client API | [Python client reference](api/client-python.md) |
| Provider registration and packaging | [Extensions](architecture/extensions.md) |
| Terminology | [Glossary](GLOSSARY.md) |
| JSON session/preset schema | [SESSION_FORMAT](SESSION_FORMAT.md) |
| Generic daemon CLI and HTTP reference | [GRAFITED_SESSION](GRAFITED_SESSION.md) |
| Independent subtractive panel | [Instrument guide](../examples/instruments/subtractive/README.md#independent-local-browser-panel) |
| Standalone synth and browser | [Standalone guide](guides/standalone.md) |
| Native examples, listening and benchmarks | [Native validation guide](guides/native-validation.md) |
| Install and consume from CMake | [Embedding guide](guides/embedding.md) |
| Build, development and regression gates | [DEVELOPMENT](DEVELOPMENT.md) |
| Architectural rationale | [ADRs](decisions/README.md) |
| Current work and evidence | [STATUS](STATUS.md) |
| Future work | [ROADMAP](ROADMAP.md) |
| Historical baseline and source map | [History manifest](history/2026-12-08-pre-consolidation/MANIFEST.md), [migration map](history/2026-12-08-documentation-map.md), [E2c4 closeout](history/2026-12-08-e2c4-closeout/MANIFEST.md) |

Keep contracts in the relevant subsystem, public syntax in format/API
reference, instructions in guides, decisions in ADRs, plans in ROADMAP
and acceptance evidence only in STATUS/history. Do not copy entire
milestone narratives into current technical references. The existing
SESSION_FORMAT and GRAFITED_SESSION paths remain canonical, avoiding
gratuitous renames and broken incoming links.
