<p align="center">
  <img src="logo/grafite-logo.png"
       alt="GRAFITE logo"
       width="220">
</p>

<h1 align="center">
  G R A F I T E
</h1>

<p align="center">
  <strong>General-purpose Real-time Audio Framework</strong>
</p>

<p align="center">
  A modular and extensible C++ engine for real-time and offline audio/DSP
  processing.
</p>

<p align="center">
  <a href="https://github.com/grafite-audio/grafite/actions/workflows/ci.yml">
    <img src="https://github.com/grafite-audio/grafite/actions/workflows/ci.yml/badge.svg?branch=develop"
         alt="C++ CI (develop)">
  </a>
  <a href="LICENSE">
    <img src="https://img.shields.io/badge/License-LGPL--3.0--or--later-blue.svg"
         alt="License: LGPL-3.0-or-later">
  </a>
</p>

---

## Overview

**GRAFITE** is a general-purpose audio processing engine designed as a
foundation for building modular, reusable, and interoperable audio
applications and DSP components.

Rather than targeting a single application type, GRAFITE provides a common
processing architecture that can support effects processors, synthesizers,
mixers, loopers, sequencers, analysis tools, and other audio systems. Simple
DSP units and complete processing subsystems can be composed using the same
graph model.

The engine is designed around a platform-independent C++ processing core,
with external audio I/O isolated behind dedicated backends. The portable
core is tested on Linux and macOS; experimental native CoreAudio and
ALSA PCM backends are implemented and hardware-tested in documented
configurations.

Real-time and offline processing share the same nodes, graphs, buffers, and
event model. Audio and discrete events are represented as separate streams
and synchronized on a common sample timeline.

> [!IMPORTANT]
> GRAFITE is an early-stage C++20 framework. Portable graph execution,
> offline WAV processing, native audio/MIDI prototypes, polyphonic synthesis,
> a local headless host and portable CMake packaging are functional.
> APIs are not stable; hardware support and real-time performance are
> validated only in documented configurations. Some features remain design goals.

## Key features and design goals

- Modular graph-based DSP architecture built around **Node**, **Port**,
  **Graph**, and **Engine** abstractions.
- Hierarchical composition through **subgraphs and composite nodes**.
- Reusable components ranging from individual DSP operations to complete
  application subsystems.
- Common processing model for **real-time and offline** execution.
- **Sample-accurate event scheduling** within audio processing blocks.
- Separation of continuous audio streams from MIDI, automation, transport,
  and other discrete events.
- Platform-independent processing core with interchangeable audio I/O
  backends.
- Real-time-oriented execution model with a clear separation between control
  and audio processing domains.
- Declarative module, graph, execution-domain and runtime definitions,
  constructed through setup-time factories and typed bindings.
- Typed persistent session definitions with versioned semantic module
  contracts, symbolic endpoints, readable/compact JSON serialization,
  initial parameter targets and reusable graph-local presets.
  See [session format](docs/SESSION_FORMAT.md).
- Generic daemon session hosting with symbolic local control, separate
  from the standalone synth application. See [session service](docs/GRAFITED_SESSION.md).
- Independent standalone synth with browser control, and optional
  generic headless host with local HTTP control; no daemon dependency
  in the portable core.
- Planned independent client SDK and optional DSP plugin SDK/host.
  See [extension architecture](docs/EXTENSION_ARCHITECTURE.md).
- Installable portable CMake target (`grafite::core`).
- C++ DSP core with future Python bindings focused on composition,
  configuration, scripting, and control.
- Architecture intended to let independently developed GRAFITE components
  and applications interoperate inside larger processing graphs.

## Contents

- [Development documentation](#development-documentation)
- [Project organization](#project-organization)
- [Design philosophy](#design-philosophy)
- [Audio and event processing](#audio-and-event-processing)
- [Processing model](#processing-model)
- [Core components](#core-components)
- [Composite nodes and subgraphs](#composite-nodes-and-subgraphs)
- [Planned DSP library](#planned-dsp-library)
- [Python integration](#python-integration)
- [Repository structure](#repository-structure)
- [Current implementation](#current-implementation)
- [Getting started](#getting-started)
- [Build system](#build-system)
- [Development roadmap](#development-roadmap)
- [Non-goals of the core](#non-goals-of-the-core)
- [Contributing](#contributing)
- [License](#license)

## Development documentation

- [Architecture and ExecutionDomain contract](docs/ARCHITECTURE.md)
- [Extension and orchestration architecture](docs/EXTENSION_ARCHITECTURE.md)
- [Development roadmap](docs/ROADMAP.md)
- [Workflow and coding conventions](docs/DEVELOPMENT.md)
- [Current development checkpoint](docs/STATUS.md)

## Project organization

<img src="https://raw.githubusercontent.com/grafite-audio/.github/aabe26ed279988179a41feec856d4526bb9e32b2/profile/assets/components/core.svg" alt="GRAFITE core component" width="72">

[GRAFITE Audio](https://github.com/grafite-audio) is the home of the
GRAFITE open-source ecosystem. This repository remains the unified
development repository for the core framework while its interfaces
mature. The portable core can be installed as a CMake package. Separate
packages for native backends, applications, the daemon, bindings and
specialized modules remain future work. The portable core and native
backend implementations remain together, with optional build targets.
See [architecture](docs/ARCHITECTURE.md) for the modularity and packaging
direction.
The shared [visual identity and brand assets](https://github.com/grafite-audio/.github/tree/main/profile/assets)
are maintained at organization level.

## Design philosophy

GRAFITE is built around a small set of architectural principles.

### Modular by design

Audio processing is represented as a graph of independent processing
components. A component may be a simple DSP operation, such as a gain stage
or filter, or a more complex processing subsystem.

The fundamental abstractions are:

- **Node** — an individual processing unit;
- **Port** — an input or output endpoint of a node;
- **Graph** — the network describing nodes and their connections;
- **Engine** — the execution environment responsible for processing the graph.

The intention is to keep these abstractions sufficiently general that the
same engine can support effects processors, synthesizers, mixers, loopers,
sequencers, analysis tools, and other audio applications.

### Reusable and interoperable applications

GRAFITE is designed so that modularity does not stop at individual DSP
components.

A complete processing graph can be encapsulated as a composite node or
subgraph. This allows a complex component, or potentially an entire
application, to expose a simple set of ports and be reused inside a larger
graph.

Conceptually:

```text
Input -> [ Pedalboard ] -> [ Looper ] -> [ Mixer ] -> Output
              |                |             |
           subgraph          subgraph       subgraph
```

A pedalboard, synthesizer, looper, mixer, or other application can therefore
be designed both as a standalone program and as a component that can
interoperate with other GRAFITE-based systems.

### Platform-independent processing core

The DSP core must not depend on a particular operating system or audio API.

Platform-specific audio I/O is isolated from the processing core. The
`AudioProcessor` interface decouples offline WAV and native CoreAudio output
drivers from the `Engine`; `EngineAudioProcessor` adapts the Engine to that
interface. CoreAudio is the first experimental native real-time backend,
and ALSA PCM on Linux is also implemented. Current synthesis hardware
validation takes place on macOS. Other optional backends such as JACK,
WASAPI, ASIO, PipeWire, or network audio remain planned.

The portable core must not require platform-specific audio APIs.

### Real-time and offline processing

The same nodes and processing graphs are intended to operate both in
real-time and offline.

A DSP node should not need to know whether its input originates from an audio
device, a file, a generated buffer, or another source. Likewise, its output
may eventually be sent to hardware, stored in a file, passed to another
application, or inspected by a test environment.

Conceptually:

```text
                  +----------------+
                  |     Graph      |
                  +-------+--------+
                          |
                 +--------+--------+
                 |                 |
             Real-time           Offline
                 |                 |
           audio backend      file / buffer
```

This separation also makes it possible to test DSP components independently
of physical audio hardware.

### Real-time-safe architecture

The real-time processing path is designed around predictable execution.

Operations such as dynamic memory allocation, blocking synchronization, file
I/O, logging, and other potentially unbounded operations should not occur in
the real-time processing thread.

GRAFITE therefore distinguishes between two execution domains:

```text
Control / non-real-time             Audio / real-time
-----------------------             -----------------

create nodes                         process blocks
configure graph                     process audio
connect ports                       process events
allocate resources
load external data
prepare state
```

Configuration and structural changes are prepared outside the audio thread
and made available to the real-time engine through mechanisms that preserve
deterministic processing.

The exact synchronization and graph-update mechanisms will be developed as
the engine architecture matures.

## Audio and event processing

GRAFITE treats continuous audio data and discrete events as separate types of
streams.

Audio is processed in blocks, while events carry timing information relative
to those blocks. This permits sample-accurate event scheduling.

For example:

```text
frame      0                                      255
           |----------------------------------------|
audio      ==========================================
events          ^             ^                 ^
               31            142               231
```

Events may eventually represent:

- MIDI messages;
- parameter changes and automation;
- transport information;
- triggers;
- control messages;
- application-specific events.

Audio and event streams remain distinct but share the same processing clock
and timeline.

## Processing model

At the center of the processing API is a processing context associated with
each block.

A `ProcessContext` is expected to provide the information required by a node
to process the current block, including concepts such as:

- audio buffers;
- event buffers;
- number of frames;
- sample rate;
- absolute frame position;
- timing and transport state.

Nodes operate exclusively on this processing representation and do not
directly interact with hardware APIs.

This creates a processing chain conceptually similar to:

```text
Backend / source
      |
      v
+-------------+
|   Engine    |
+------+------+
       |
       v
+-------------+
|    Graph    |
+------+------+
       |
       +----> Node ----> Node ----> Node
                              |
                              +----> ...
```

## Core components

The initial architecture is organized around the following components.

### AudioBuffer

`AudioBuffer` represents blocks of audio samples used by the DSP engine.

Its design will account for channel organization, sample representation,
memory ownership and non-owning views, and the requirements of real-time
processing.

The internal DSP representation is intentionally separated from the sample
format used by external audio devices.

### Port

Ports represent node inputs and outputs.

GRAFITE will support at least two logical stream domains:

- audio ports;
- event ports.

Ports define how nodes are connected without exposing the implementation of
the underlying audio backend.

### Node

A `Node` is the fundamental processing unit.

Nodes may implement simple operations such as gain or filtering, generators
such as oscillators, routing operations such as mixing, event processing, or
complex subsystems.

Nodes are expected to follow a lifecycle broadly based on preparation,
processing, and reset operations.

### Graph

A `Graph` describes the processing topology.

It is responsible for representing nodes and their connections and for
providing the information required to determine a valid processing order.

Graph construction and modification belong to the non-real-time control
domain.

### Engine

The `Engine` coordinates execution of a graph.

Its responsibilities include processing blocks, coordinating timing and
scheduling, and interfacing the platform-independent processing model with
external I/O mechanisms.

The exact boundary between the engine, graph scheduler, and backend
implementations will be refined during development.

### Events

Events are timestamped relative to the audio processing timeline and can
occur at arbitrary sample offsets inside a processing block.

MIDI will be one supported event type rather than a special case embedded in
the audio architecture.

### Backends

Backends connect GRAFITE to external audio systems.

The backend layer is intentionally separated from the core so that different
platforms and execution environments can use the same processing graph.

Offline WAV processing and experimental CoreAudio capture and stereo
output on macOS are implemented, including FIFO buffering, adaptive
resampling and callback diagnostics. Experimental ALSA PCM capture
and playback are also implemented; JACK remains planned.

## Composite nodes and subgraphs

Hierarchical composition is a central design goal.

A graph should be able to expose selected inputs and outputs and behave as a
single node inside another graph:

```text
                 Composite Node
        +-----------------------------+
audio ->|  Node -> Node -> Node       |-> audio
event ->|      \-> Node ->/          |-> event
        +-----------------------------+
```

This enables reusable processing modules at multiple scales, from individual
effects to complete application subsystems.

Hierarchical graphs also provide a natural foundation for future
configuration, serialization, graphical editors, and application-level
composition.

## Planned DSP library

GRAFITE already provides reusable gain, oscillators, VCA, ADSR envelopes,
state-variable filters, LFO, control math, modulation depth and MIDI note
control, together with graph routing, mixing and polyphonic synthesis.

The DSP library can grow further into dynamics, delays, effects, analysis,
and other processing categories without changing the fundamental graph model.

## Python integration

The real-time engine and DSP path are implemented in C++.

Python bindings are planned for higher-level tasks such as:

- graph construction;
- configuration;
- scripting;
- interactive experimentation;
- application control;
- offline workflows.

Python is not intended to execute sample-level DSP operations in the
real-time processing path.

A future workflow may therefore look conceptually like:

```text
Python
   |
   | configuration and control
   v
C++ Graph / Engine
   |
   | real-time processing
   v
C++ DSP
```

## Repository structure

The implementation is currently predominantly header-only:

```text
grafite/
├── include/grafite/      # Public core, control, DSP, event, I/O, runtime
│   └── backend/         # Offline and optional native backends
├── src/backend/         # Compiled native ALSA and CoreMIDI sources
├── apps/
│   ├── common/          # Internal application synthesis recipes
│   ├── common/          # Shared application/service support
│   ├── grafited/        # Generic headless session host
│   └── synth/           # Standalone polyphonic synth and WebUI
├── examples/             # Standalone offline and native programs
├── tests/                # Software, integration and consumer tests
├── tools/                # Development/benchmark scripts and Python tests
├── cmake/                # Diagnostics and package configuration
├── docs/                 # Architecture, roadmap, workflow and history
├── bindings/python/      # Planned bindings (placeholder)
└── CMakeLists.txt
```

Platform-specific code is isolated from the portable processing core.

## Current implementation

### Portable processing

- Typed audio/event ports, planar buffers, graph compilation and
  topological execution, variable-size processing blocks.
- Hierarchical composite nodes and fixed multi-graph execution domains,
  including deterministic same-block routing and fan-in mixing.
- Sample-accurate event ingress, scalar parameter control, smoothing,
  coherent state publication, and MIDI CC mapping.
- Setup-time module registry and declarative graph, domain and runtime
  builders; reusable RuntimeHost and RuntimeSession lifecycle.
- PCM16 WAV reading/writing and offline processing.
- Oscillators, gain, envelopes, state-variable filters, LFOs and
  modulation, MIDI note handling and fixed-capacity polyphonic voices.
  The synth recipe supports 1–128 preallocated voices, shared controls,
  voice stealing and short overlap transitions.

### Native audio and applications

- Experimental CoreAudio input/output and ALSA PCM capture/playback;
  FIFO-based adaptive clock-drift compensation and diagnostic resampling.
- CoreMIDI and ALSA Sequencer input, ordered MIDI event scheduling and
  processing-clock mapping. Remaining Linux native acceptance and
  physical latency measurements are tracked separately.
- Optional grafited foreground host for declarative sessions, with
  native or null audio output, symbolic control and explicit event input
  capability discovery and explicit exclusive or merged native MIDI bindings.
- Independent grafite_synth application, with one to four polyphonic
  instruments, native MIDI, Panic, stereo mix and embedded browser UI.
- Shared loopback-only authenticated HTTP/JSON transport. The generic
  daemon contains no synth UI or instrument-specific routes.
- Optional daemon output protection, enabled by default, distinct from
  generic DSP semantics.

### Engineering and validation

- C++20, CMake 3.16+, portable header-only core exported as
  `grafite::core`, independent installed and source consumer tests.
- Always-active deterministic checks in Debug and Release, allocation
  probes, numerical regressions, optional warning and sanitizer modes.
- Linux GCC/Clang and macOS Apple Clang CI, including separate ASan/UBSan
  and targeted TSan configurations.
- Documented native audio/MIDI trials, including macOS connected-domain
  loopback and polyphony and Linux ALSA validation.

The 5.10.C consolidation increments are implemented and passed local
macOS verification. All eight configurations of the final C5 CI passed,
including the resubmitted macOS Release job (2026-12-08).
See the [current checkpoint](docs/STATUS.md) for precise acceptance
scope, outstanding validation and the latest verified revision.
Sanitizer and allocation tests do not establish hard real-time safety
or measured hardware latency.

Session files, preset persistence, live topology replacement,
parallel DSP, generalized mixed streams, JACK and Python bindings are
not yet implemented.

## Getting started

GRAFITE requires CMake 3.16 or later and a C++20 compiler.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug &&
cmake --build build --parallel &&
ctest --test-dir build --output-on-failure &&
python3 -m unittest discover -s tools/tests &&
echo "ALL CHECKS PASSED"
```

### Offline WAV example

Process a PCM16 WAV with a gain of 0.5:

```sh
./build/grafite_wav_gain input.wav output.wav 0.5
```

The example uses `FileAudioBackend` and `EngineAudioProcessor`.

### CoreAudio examples (macOS only)

```sh
./build/grafite_coreaudio_probe
./build/grafite_coreaudio_sine
./build/grafite_coreaudio_engine_loopback --monitor --drift --duration 30 --window 10
./build/grafite_coreaudio_engine_loopback --multigraph --monitor --drift --duration 30 --window 10
```

The probe checks AudioUnit availability. The sine example plays a quiet
440 Hz stereo tone for approximately three seconds. Lower speaker volume
before running it. The loopback exercises live input, drift compensation and DSP output.
Use headphones or low volume to avoid feedback. The engine loopback
accepts --gain (0..1, default 0.02) and reports output RMS and peak.
Use headphones when increasing the gain. Hardware audio execution
is not exercised by CI.

### Native MIDI synthesis (macOS)

```sh
./build/grafite_coremidi_synth --list
./build/grafite_coremidi_synth 0 30 0.1 1 sine
./build/grafite_coremidi_synth 0 30 0.1 1 saw lp 1000 0.707 --voices=8
```

The optional --voices=N selects fixed-capacity polyphony; otherwise
the original monophonic legato controller is used. See
[development instructions](docs/DEVELOPMENT.md) for all options and
validation scope. Add --profile to obtain processing-time statistics.
Use low playback volume.

### Offline polyphony benchmark

Use an optimized build for performance measurements (Debug for tests):

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release &&
cmake --build build-release --parallel &&
./build-release/grafite_polyphony_benchmark 1000 512 48000
```

The benchmark sweeps fixed-capacity pools of 1–128 occupied voices in
simple and full DSP configurations. Timing compares processor wall time
to the nominal frame budget, not hardware XRUNs or deadline misses.

### Headless grafited host

```sh
./build/grafited --backend=null --seconds=2 \
    --session=examples/session/monophonic.session.json
./build/grafited --help

./build/grafite_synth --self-test
./build/grafite_synth --backend=null --seconds=2 --demo --state
./build/grafite_synth --help
```

Both executables use the same DSP core and foreground lifecycle, and
stop on Ctrl-C/SIGTERM or their configured duration. grafited requires
a session file and serves the generic symbolic API. A standalone
Python client is provided in examples/session/sessionctl.py.
See [session service](docs/GRAFITED_SESSION.md).

grafite_synth retains the polyphonic prototype's native MIDI, demo,
Panic, self-tests and WebUI. It hosts the core in-process, not through
grafited. On POSIX, --listen=PORT enables the authenticated loopback
control API and the synth UI at http://127.0.0.1:PORT/.
Set a random GRAFITED_TOKEN and enter it in the UI. No listener by
default. Optional --instruments=1..4 prepares independent instruments
on a shared domain with stereo mix. See [development instructions](docs/DEVELOPMENT.md).
Full daemon-backed polyphonic composition is the next development step.

## Build system

CMake defines the portable `grafite::core` interface target (the existing
`grafite_core` target remains available in source builds). Standalone
defaults are listed below. When embedded through add_subdirectory, tests,
examples, native backends, daemon, synth and installation default to OFF.

- `GRAFITE_BUILD_TESTS` (default `ON`).
- `GRAFITE_BUILD_EXAMPLES` (default `ON`).
- `GRAFITE_BUILD_COREAUDIO` (default `ON`, macOS only; used by native
  examples and the daemon).
- `GRAFITE_BUILD_COREMIDI` (default `ON`, macOS only).
- `GRAFITE_BUILD_ALSA` (default `OFF`, Linux only).
- `GRAFITE_BUILD_DAEMON` (default `ON`, optional generic grafited executable).
- `GRAFITE_BUILD_SYNTH` (default `ON`, independent standalone synth application).
- `GRAFITE_INSTALL` (default `ON`, portable core package).

The [C++ CI workflow](https://github.com/grafite-audio/grafite/actions/workflows/ci.yml)
runs for pushes to `develop` and pull requests targeting `develop` or
`main`. It compiles the core, tests, and examples on Ubuntu/GCC,
Ubuntu/Clang, and macOS/Apple Clang in Debug and Release, then runs
CTest, Python and frontend regressions. Separate Linux jobs exercise
ASan/UBSan and targeted TSan. Hardware audio execution is excluded.

The badge at the top reports the combined workflow result on `develop`,
not physical audio-device compatibility or measured real-time latency.

### Install and use from an independent CMake project

The first installable package is header-only and portable. It has no
daemon, GUI or platform SDK dependency. Build optional native backends
from the source repository for now.

```sh
cmake -S . -B build-package \
    -DCMAKE_BUILD_TYPE=Release \
    -DGRAFITE_BUILD_TESTS=OFF \
    -DGRAFITE_BUILD_EXAMPLES=OFF \
    -DGRAFITE_BUILD_DAEMON=OFF \
    -DGRAFITE_BUILD_SYNTH=OFF \
    -DGRAFITE_BUILD_COREAUDIO=OFF \
    -DGRAFITE_BUILD_COREMIDI=OFF \
    -DGRAFITE_BUILD_ALSA=OFF \
    -DGRAFITE_INSTALL=ON
cmake --build build-package
cmake --install build-package --prefix "$PWD/_install"
```

Consumer CMakeLists.txt:

```cmake
cmake_minimum_required(VERSION 3.16)
project(my_audio_app LANGUAGES CXX)
find_package(grafite 0.1.0 CONFIG REQUIRED)
add_executable(my_audio_app main.cpp)
target_link_libraries(my_audio_app PRIVATE grafite::core)
```

Configure the consumer with `-DCMAKE_PREFIX_PATH=/path/to/_install`.
C++20 and the include directory propagate from the target. For source
embedding, use `add_subdirectory(path/to/grafite)` and the same target.
The pre-1.0 package matches the exact project version; no stable API
or ABI is promised. Relative GNUInstallDirs destinations permit relocation.
Native backend headers/targets and applications are not part of this first
portable install. The `installed_consumer` and `subproject_consumer`
CTest regressions exercise both paths independently.

## Development roadmap

Development proceeds in small, tested increments on `develop`.

Milestone 5.10.6 provides session definitions, JSON persistence,
presets and generic session hosting. Standalone synth extraction is
validated by the maintainer and all eight CI jobs. Next: generic typed composition
and independent client SDK examples. Standalone applications may use
the library directly; orchestrated clients delegate DSP to grafited.
Neither is required to support both models. Optional native DSP
plugins and dynamic graph orchestration are separate planned extensions.
No file I/O or parsing in the audio thread. Native I/O and parallel
DSP execution remain explicit milestones; retain serial reference
execution and deterministic scheduling. See the
[detailed roadmap](docs/ROADMAP.md).

## Non-goals of the core

GRAFITE is not intended to hard-code the architecture of a particular audio
application.

The core should therefore not assume that it is running a pedalboard,
synthesizer, DAW, mixer, sequencer, or looper. These are applications and
compositions that can be built using the same underlying engine.

Likewise, platform-specific audio APIs, user interfaces, file formats, and
application-specific behavior should not leak into the fundamental DSP
abstractions unless they represent genuinely general concepts.

## Contributing

GRAFITE is at an early stage of development. See the [development workflow and coding conventions](docs/DEVELOPMENT.md).
Further contribution procedures will be documented as the implementation
matures.

Architectural changes should preserve the central goals of modularity,
real-time safety, portability, reuse, and interoperability.

## License

GRAFITE is free software distributed under the **GNU Lesser General Public
License, version 3 or later**.

SPDX-License-Identifier: `LGPL-3.0-or-later`

See the `LICENSE` file for the complete license terms.

Copyright (c) 2026 GRAFITE contributors.
