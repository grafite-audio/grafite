# Documentation migration map — 2026-12-08

The [manifest](2026-12-08-pre-consolidation/MANIFEST.md) identifies
the original Git blobs and immutable source tree. Every original line
is covered by one contiguous range below; original content remains
available unchanged in the archived blob. Every source heading is
also listed with its original line number. Destinations identify the
current technical topic, relevant guide, decision or plan; they do not
assert that superseded text remains a current contract. Historical
validation is retained in the archived originals and rolling STATUS.
The mapping is a review aid, not proof of semantic equivalence to code.

## README.md

| Original lines | Current destination / disposition |
| --- | --- |
| [1–139](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/README.md#L1-L139) | `../README.md`; `INDEX.md`; `architecture/extensions.md` |
| [140–421](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/README.md#L140-L421) | `ARCHITECTURE.md`; `architecture/core.md`; `architecture/runtime.md`; `architecture/events-and-control.md`; `architecture/backends.md` |
| [422–485](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/README.md#L422-L485) | `ROADMAP.md`; `architecture/extensions.md` |
| [486–543](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/README.md#L486-L543) | `ARCHITECTURE.md`; `STATUS.md`; `architecture/` |
| [544–637](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/README.md#L544-L637) | `../README.md`; `guides/native-validation.md`; `guides/standalone.md`; `GRAFITED_SESSION.md` |
| [638–704](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/README.md#L638-L704) | `DEVELOPMENT.md`; `guides/embedding.md` |
| [705–753](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/README.md#L705-L753) | `ROADMAP.md`; `../README.md`; `DEVELOPMENT.md` |

<details>
<summary>Original heading inventory</summary>

- L33: Overview
- L62: Key features and design goals
- L96: Contents
- L116: Development documentation
- L124: Project organization
- L140: Design philosophy
- L144: Modular by design
- L161: Reusable and interoperable applications
- L183: Platform-independent processing core
- L197: Real-time and offline processing
- L224: Real-time-safe architecture
- L253: Audio and event processing
- L283: Processing model
- L321: Core components
- L325: AudioBuffer
- L336: Port
- L348: Node
- L359: Graph
- L369: Engine
- L380: Events
- L388: Backends
- L400: Composite nodes and subgraphs
- L422: Planned DSP library
- L431: Python integration
- L461: Repository structure
- L486: Current implementation
- L488: Portable processing
- L504: Native audio and applications
- L521: Engineering and validation
- L544: Getting started
- L556: Offline WAV example
- L566: CoreAudio examples (macOS only)
- L583: Native MIDI synthesis (macOS)
- L597: Offline polyphony benchmark
- L611: Headless grafited host
- L638: Build system
- L665: Install and use from an independent CMake project
- L705: Development roadmap
- L721: Non-goals of the core
- L734: Contributing
- L743: License

</details>

## docs/ARCHITECTURE.md

| Original lines | Current destination / disposition |
| --- | --- |
| [1–32](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1-L32) | `ARCHITECTURE.md` |
| [33–104](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L33-L104) | `ARCHITECTURE.md`; `architecture/core.md`; `architecture/runtime.md` |
| [105–438](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L105-L438) | `architecture/runtime.md`; `guides/native-validation.md` |
| [439–501](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L439-L501) | `architecture/backends.md` |
| [502–597](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L502-L597) | `architecture/core.md` |
| [598–769](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L598-L769) | `architecture/events-and-control.md` |
| [770–813](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L770-L813) | `architecture/backends.md` |
| [814–1006](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L814-L1006) | `architecture/dsp.md` |
| [1007–1045](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1007-L1045) | `guides/native-validation.md`; `architecture/services-and-applications.md` |
| [1046–1112](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1046-L1112) | `architecture/dsp.md` |
| [1113–1145](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1113-L1145) | `architecture/backends.md`; `guides/native-validation.md` |
| [1146–1254](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1146-L1254) | `architecture/dsp.md`; `architecture/events-and-control.md` |
| [1255–1354](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1255-L1354) | `architecture/events-and-control.md`; `architecture/dsp.md` |
| [1355–1440](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1355-L1440) | `decisions/0002-application-models.md`; `architecture/extensions.md` |
| [1441–1500](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1441-L1500) | `architecture/runtime.md` |
| [1501–1580](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1501-L1580) | `architecture/backends.md`; `ROADMAP.md` |
| [1581–1817](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1581-L1817) | `architecture/services-and-applications.md`; `guides/standalone.md`; `ROADMAP.md` |
| [1818–1895](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1818-L1895) | `architecture/services-and-applications.md`; `guides/standalone.md` |
| [1896–1965](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1896-L1965) | `architecture/extensions.md` |
| [1966–2002](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L1966-L2002) | `architecture/runtime.md` |
| [2003–2033](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2003-L2033) | `architecture/extensions.md`; `architecture/services-and-applications.md` |
| [2034–2071](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2034-L2071) | `decisions/0004-serial-reference.md` |
| [2072–2088](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2072-L2088) | `decisions/0001-realtime-constraints.md`; `decisions/0005-portable-session.md` |
| [2089–2144](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2089-L2144) | `architecture/events-and-control.md`; `architecture/backends.md` |
| [2145–2193](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2145-L2193) | `architecture/core.md`; `architecture/services-and-applications.md` |
| [2194–2239](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2194-L2239) | `architecture/services-and-applications.md` |
| [2240–2274](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2240-L2274) | `architecture/extensions.md`; `guides/embedding.md`; `DEVELOPMENT.md` |
| [2275–2338](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2275-L2338) | `architecture/services-and-applications.md` |
| [2339–2471](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2339-L2471) | `architecture/session.md`; `SESSION_FORMAT.md` |
| [2472–2522](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2472-L2522) | `architecture/services-and-applications.md`; `GRAFITED_SESSION.md` |
| [2523–2546](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2523-L2546) | `decisions/0002-application-models.md`; `decisions/0006-extension-boundaries.md` |
| [2547–2577](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2547-L2577) | `architecture/events-and-control.md` |
| [2578–2589](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2578-L2589) | `GRAFITED_SESSION.md`; `architecture/services-and-applications.md` |
| [2590–2605](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2590-L2605) | `architecture/events-and-control.md`; `decisions/0003-event-source-ownership.md` |
| [2606–2617](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ARCHITECTURE.md#L2606-L2617) | `ROADMAP.md` |

<details>
<summary>Original heading inventory</summary>

- L1: GRAFITE architecture
- L15: Navigation
- L33: 1. Scope and invariants
- L53: 2. Current baseline
- L89: 3. Target separation of responsibilities
- L105: 4. ExecutionDomain: first implementation contract
- L111: 4.1 Ownership and configuration
- L130: 4.2 Processing and timeline
- L151: 4.3 Buffers and lifecycle
- L169: 4.4 Acceptance criteria
- L184: 5. Multi-graph domain (implemented baseline and design constraints)
- L227: 5.1 Multi-graph ownership increment
- L289: 5.2 Declarative audio connections (increment 5.5.3)
- L317: 5.3 Topological execution-order compilation (increment 5.5.4)
- L340: 5.4 Installed execution plan and same-block routing (5.5.5)
- L384: 5.5 Deterministic inter-graph fan-in (5.5.6)
- L415: 5.6 Backend adapter and connected loopback (5.5.7)
- L439: 5.7 Native backend contracts (milestone 5.6.7)
- L471: 5.7.1 Header organization and lifecycle details
- L502: 5.8 Hierarchical graph composition (milestone 5.7)
- L512: 5.8.1 Graph event boundaries (5.7.1)
- L542: 5.8.2 Composite node (5.7.2, locally validated)
- L598: 5.9 Control plane and external event ingress (milestone 5.8)
- L608: 5.9.1 Absolute-frame event ingress (locally validated)
- L663: 5.9.2 Scalar parameter model (5.8.2, locally validated)
- L721: 5.9.3 Processing clock and timed MIDI input (5.8.3a, validated on macOS and CI)
- L770: 5.9.4 Native CoreMIDI input (5.8.3b, locally validated on macOS)
- L814: 5.9.5 First reusable synthesis nodes (locally validated on macOS)
- L856: 5.9.6 Multi-waveform oscillator (locally validated on macOS)
- L873: 5.9.7 TPT state variable filter (locally validated on macOS)
- L897: 5.9.8 Modular modulation (locally validated on macOS)
- L923: 5.9.9 Advanced monophonic MIDI controls (locally validated on macOS)
- L951: 5.9.10 Fixed-capacity polyphonic instruments (locally validated)
- L1007: 5.9.11 Native polyphonic synthesis example (locally validated)
- L1028: 5.9.12 Opt-in processing profiling (locally validated)
- L1046: 5.9.13 Shared polyphonic instrument parameters (locally validated)
- L1082: 5.9.14 Dynamic envelope and modulation depth (locally validated)
- L1113: 5.9.15 Native ALSA Sequencer input (initial implementation)
- L1134: 5.9.16 Native Linux synthesis example (implementation pending validation)
- L1146: 5.9.17 Opt-in scalar smoothing (validation pending)
- L1177: 5.9.18 Bounded voice stealing transition (locally validated)
- L1209: 5.9.19 Waveform-preserving overlap reserve (locally validated)
- L1255: 5.9.20 Real-time state publication (locally validated)
- L1305: 5.9.21 MIDI CC mapping and application parameter input (locally validated)
- L1355: 6. Platform and application architecture
- L1405: 6.1 Repository and package evolution
- L1441: 6.2 Runtime Host and session lifecycle (5.10.1)
- L1501: 6.3 Heterogeneous stream and transport direction
- L1580: 6.4 Daemon and frontend direction
- L1596: 6.5 Initial grafited executable (historical 5.10.2 design)
- L1660: 6.6 Local HTTP control protocol v1 (5.10.3)
- L1714: 6.7 Communication policy and first browser frontend (5.10.4)
- L1790: 6.8 Listener restart and native MIDI diagnostics (5.10.4b)
- L1818: 6.9 Fixed multigraph instrument hosting (5.10.5a)
- L1871: 6.10 Multi-instrument browser control (5.10.5b)
- L1896: 6.11 Setup-time module registry and factories (5.10.5c)
- L1933: 6.12 Declarative graph construction (5.10.5d)
- L1966: 6.13 Declarative domain and runtime construction (5.10.5e)
- L2003: 6.14 Declarative hosting of the existing synth application (5.10.5f)
- L2034: 6.15 Future multicore DSP execution (agreed 2026-12-07)
- L2072: 6.16 Consolidation constraints before session persistence
- L2089: 6.17 Processing-time and ordered native MIDI (5.10.C2)
- L2145: 6.18 Audio boundary robustness and output protection (5.10.C3)
- L2194: 6.19 Application boundaries and local transport (5.10.C4)
- L2240: 6.20 Portable package and repository hygiene (5.10.C5)
- L2275: 6.21 Live control transport resilience (5.10.C6a)
- L2294: 6.22 Emergency control and diagnostics (5.10.C6b)
- L2339: 6.23 Persistent session model (5.10.6a)
- L2380: 6.24 Session JSON and file I/O (5.10.6b)
- L2426: 6.25 Initial parameter state and graph presets (5.10.6c)
- L2472: 6.26 Generic daemon session hosting (5.10.6d)
- L2500: 6.27 Standalone application extraction (5.10.6e1)
- L2523: 6.28 Extension architecture and central orchestration
- L2547: 6.29 Explicit event input capabilities (E2c1)
- L2578: 6.30 Exclusive startup event source binding (E2c2a)
- L2590: 6.31 Bounded shared ingress (E2c2b)
- L2606: 7. Open decisions

</details>

## docs/EXTENSION_ARCHITECTURE.md

| Original lines | Current destination / disposition |
| --- | --- |
| [1–8](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/EXTENSION_ARCHITECTURE.md#L1-L8) | `EXTENSION_ARCHITECTURE.md`; `decisions/README.md` |
| [9–54](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/EXTENSION_ARCHITECTURE.md#L9-L54) | `decisions/0002-application-models.md`; `architecture/extensions.md` |
| [55–106](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/EXTENSION_ARCHITECTURE.md#L55-L106) | `decisions/0006-extension-boundaries.md`; `ROADMAP.md` |
| [107–158](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/EXTENSION_ARCHITECTURE.md#L107-L158) | `architecture/extensions.md`; `architecture/session.md`; `architecture/events-and-control.md` |
| [159–269](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/EXTENSION_ARCHITECTURE.md#L159-L269) | `decisions/0006-extension-boundaries.md`; `ROADMAP.md`; `STATUS.md` |
| [270–317](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/EXTENSION_ARCHITECTURE.md#L270-L317) | `architecture/session.md`; `SESSION_FORMAT.md` |
| [318–358](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/EXTENSION_ARCHITECTURE.md#L318-L358) | `architecture/events-and-control.md`; `GRAFITED_SESSION.md` |

<details>
<summary>Original heading inventory</summary>

- L1: Extension and orchestration architecture
- L9: 1. Two independent application models
- L35: 2. Dependency boundaries
- L55: 3. Client SDK and wire contract
- L107: 4. Typed composition and provider registration
- L159: 5. Native DSP plugins
- L222: 6. Validation gates and development sequence
- L260: References considered
- L270: E2b1 implementation boundary
- L283: E2b2 implementation boundary
- L296: E2b closing review (2026-12-08)
- L318: E2c1 implementation boundary
- L339: E2c2a startup ownership boundary
- L349: E2c2b explicitly shared ingress

</details>

## docs/DEVELOPMENT.md

| Original lines | Current destination / disposition |
| --- | --- |
| [1–249](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/DEVELOPMENT.md#L1-L249) | `DEVELOPMENT.md` |
| [250–579](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/DEVELOPMENT.md#L250-L579) | `guides/native-validation.md` |
| [580–803](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/DEVELOPMENT.md#L580-L803) | `guides/standalone.md`; `guides/native-validation.md`; `architecture/dsp.md` |
| [804–823](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/DEVELOPMENT.md#L804-L823) | `DEVELOPMENT.md`; `guides/embedding.md` |
| [824–860](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/DEVELOPMENT.md#L824-L860) | `guides/native-validation.md` |
| [861–1048](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/DEVELOPMENT.md#L861-L1048) | `DEVELOPMENT.md`; `STATUS.md` |

<details>
<summary>Original heading inventory</summary>

- L1: Development workflow and conventions
- L5: Branch and change policy
- L44: Review-driven consolidation (5.10.C)
- L57: Always-active C++ test checks
- L78: Optional diagnostic builds (C1b)
- L151: Audio robustness regression
- L164: Multi-instrument frontend regression
- L175: Module registry regression
- L184: Declarative graph regression
- L192: Declarative domain/runtime regression
- L200: Declarative grafited hosting regression
- L209: Local build and verification
- L250: Native MIDI input validation (macOS)
- L267: Native MIDI input validation (Linux)
- L290: Native synthesis validation (Linux)
- L319: First native synthesis voice (macOS)
- L383: Native polyphonic synthesis (macOS)
- L410: Processing profiling and offline polyphony benchmark
- L450: Native smoothing and mix comparison
- L459: Native voice stealing transition
- L477: Native waveform overlap
- L499: State publication
- L517: MIDI CC and application control
- L542: Runtime Host and native session lifecycle
- L580: Standalone synth service
- L617: Local HTTP control v1
- L695: First web frontend
- L733: Restart and MIDI troubleshooting
- L756: Fixed multigraph hosting
- L788: Shared instrument parameters
- L804: Portable package and external consumption
- L824: Native loopback benchmark sweeps
- L861: Code conventions
- L889: Typed session definitions
- L904: Session JSON and file I/O
- L918: Presets and initial parameter targets
- L928: Generic daemon sessions
- L938: Independent application builds
- L949: Extension development
- L961: Documentation maintenance
- L972: Coordinated provider registration (E2a)
- L983: Declarative composite sessions (E2b1)
- L992: Declarative voice sessions (E2b2)
- L1001: E2b closing checks
- L1013: E2c1 explicit control capability regression
- L1027: E2c2a exclusive source ownership regression
- L1039: E2c2b shared ingress regression

</details>

## docs/ROADMAP.md

| Original lines | Current destination / disposition |
| --- | --- |
| [1–122](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ROADMAP.md#L1-L122) | `STATUS.md`; `ROADMAP.md (remaining native work)` |
| [123–265](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ROADMAP.md#L123-L265) | `STATUS.md`; `architecture/`; `ROADMAP.md (deferred engineering)` |
| [266–350](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ROADMAP.md#L266-L350) | `STATUS.md`; `architecture/session.md`; `ROADMAP.md`; `decisions/0006-extension-boundaries.md` |
| [351–472](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/ROADMAP.md#L351-L472) | `ROADMAP.md`; `decisions/0004-serial-reference.md`; `decisions/0006-extension-boundaries.md` |

<details>
<summary>Original heading inventory</summary>

- L1: Development roadmap
- L7: Completed baseline
- L19: Completed milestone 5.5: execution domains
- L41: Native ALSA on Linux (remaining hardware work deferred)
- L81: Completed portable-core milestone 5.7: hierarchical composition
- L98: Portable-core milestone 5.8: control plane and events
- L123: Subsequent priorities (order indicative)
- L151: Current milestone 5.10: Runtime Host, grafited and first frontend
- L197: Completed milestone 5.10.C: technical consolidation
- L239: 5.10.C6: operational robustness
- L266: 5.10.6: session configuration and persistence
- L351: Longer-term priorities (order indicative)
- L388: Indicative post-5.10 sequence
- L423: Ecosystem and packaging direction
- L437: Documentation and user manual milestone
- L465: Continuous engineering work

</details>

## docs/STATUS.md

| Original lines | Current destination / disposition |
| --- | --- |
| [1–380](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/STATUS.md#L1-L380) | `STATUS.md (rolling gate)`; `exact archived evidence` |

<details>
<summary>Original heading inventory</summary>

- L1: Development checkpoint
- L5: Current checkpoint — start here
- L152: Current work: 5.10.C6
- L210: Next work: 5.10.6
- L375: Historical evidence

</details>

## docs/SESSION_FORMAT.md

| Original lines | Current destination / disposition |
| --- | --- |
| [1–242](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/SESSION_FORMAT.md#L1-L242) | `SESSION_FORMAT.md`; `architecture/session.md`; `architecture/events-and-control.md` |

<details>
<summary>Original heading inventory</summary>

- L1: GRAFITE session format
- L9: Schema 1
- L83: API and validation
- L122: Initial parameter state and presets
- L172: Session-local composite types (E2b1)
- L191: Declarative polyphonic templates (E2b2)
- L231: Explicit event input capabilities (E2c1)

</details>

## docs/GRAFITED_SESSION.md

| Original lines | Current destination / disposition |
| --- | --- |
| [1–175](https://github.com/grafite-audio/grafite/blob/76b2a010d0c9c78f6648c444edeb4d2ec66a8db2/docs/GRAFITED_SESSION.md#L1-L175) | `GRAFITED_SESSION.md`; `architecture/services-and-applications.md` |

<details>
<summary>Original heading inventory</summary>

- L1: Generic session hosting in grafited
- L10: Command line
- L27: Event source binding
- L82: Local HTTP v1
- L159: Independent Python client

</details>

## Explicit supersessions

- Single-graph and pre-fan-in historical domain descriptions: current
  multi-graph same-block deterministic fan-in; no intergraph events.
- Old strict-only native packet timestamp rule: ordered packet mapping,
  one snapshot per packet and batch-level processing anchor.
- Single SPSC per destination descriptions: explicit independent source
  queues, bounded consumer-side merge, unchanged one producer per queue.
- Original synth-specific daemon/legacy browser path: standalone
  grafite_synth and independent generic grafited.
- Old single-slot/one-second header transport: current bounded slots,
  header/response deadlines and live degradation isolation.
- Requested vs applied state, old heuristic MIDI discovery and pre-template
  descriptions: current typed capabilities, declarative hierarchy,
  stopped applied capture. Generic emergency/live state remain planned.
- Original Release assert-based checks: always-active test checks in
  Debug and Release. Historical command results are not silently promoted.
- Old validation counts, run IDs and development chronology: STATUS/history.
- Proposed major.minor, compact schema, voice interface, host config,
  automatic token discovery, host mute, SDK and plugin ABI: ROADMAP/ADRs,
  not current functionality.

Reconcile any remaining discrepancy against actual source before
changing a contract; record unverified details explicitly rather than
silently treating archived proposals as implemented. Historical internal
links may point to their original tree; immutable source links above
preserve their original navigation.
