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

GRAFITE is a modular, extensible C++20 audio/DSP framework, not a single
synthesizer or DAW. Nodes and graphs support reusable processing in
real-time and offline applications, with sample-accurate events on a
shared processing timeline and explicit ownership.

The portable core is independently embeddable. Optional native audio
and MIDI backends, hierarchical and polyphonic composition, persistent
JSON sessions, a generic headless host and an independent standalone
synth are available. APIs and formats are experimental; hardware support
and deadline performance are configuration-specific. See the
[current checkpoint](docs/STATUS.md) for validation and limitations.

## Build and test

Requires CMake 3.16+, a C++20 compiler and Python 3 for development
checks. Install Node.js for the complete frontend regression sequence
below; it is optional for building and running the C++ core.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug &&
cmake --build build --parallel &&
ctest --test-dir build --output-on-failure &&
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release &&
cmake --build build-release --parallel &&
ctest --test-dir build-release --output-on-failure &&
python3 -m unittest discover -s tools/tests &&
node tests/runtime/grafited_web.cjs &&
echo "ALL CHECKS PASSED"
```

For a core-only build without Node.js, omit the explicit node command;
report the omitted frontend check rather than full acceptance.

On Linux enable ALSA explicitly with -DGRAFITE_BUILD_ALSA=ON (install
development headers first). CoreAudio/CoreMIDI are optional macOS targets.
Use the [development guide](docs/DEVELOPMENT.md) for build options, older
CTest compatibility and validation commands. CI is software-only.

## Quick start

Standalone synth (silent software smoke check, no daemon):

```sh
./build/grafite_synth --self-test
./build/grafite_synth --backend=null --seconds=2 --demo --state
```

Generic headless host, entirely declarative eight-voice instrument:

```sh
./build/grafited --backend=null --seconds=2 \
    --session=examples/session/polyphonic.session.json
```

On macOS or Linux with the respective backends compiled, enumerate MIDI
with grafited --list-midi and choose the actual source index. See the
[daemon guide](docs/GRAFITED_SESSION.md) for exclusive/merged source
binding, automatic local discovery, machine-local host configuration,
scoped emergency control and session saving. Use low playback
volume for physical audio tests.

Offline WAV processing (PCM16):

```sh
./build/grafite_wav_gain input.wav output.wav 0.5
```

Embed the portable core from CMake:

```cmake
find_package(grafite 0.1.0 CONFIG REQUIRED)
target_link_libraries(my_audio_app PRIVATE grafite::core)
# Use grafite::session instead for JSON session/preset codecs and migration.
```

See the [embedding guide](docs/guides/embedding.md) for installation,
add_subdirectory and independent consumer configuration.
Applications controlling an existing daemon can instead link `grafite::client`
or install the pure Python `grafite-client` package from this checkout.
See the [client guide](docs/guides/client.md) for client-only builds,
external application examples and lifecycle/error handling. The
[connected multi-client demonstration](examples/multi_client/README.md)
verifies actual signal transfer and scheduled control using independent
C++ and Python applications and one daemon. The
[C++ API](docs/api/client-cpp.md) and [Python API](docs/api/client-python.md)
references list public types and methods.

## Documentation

| Start here | Content |
| --- | --- |
| [Documentation index](docs/INDEX.md) | All reference and guide entry points |
| [Architecture](docs/ARCHITECTURE.md) | Dependencies, ownership, diagrams and subsystem references |
| [Session format](docs/SESSION_FORMAT.md) | JSON and presets |
| [Generic daemon](docs/GRAFITED_SESSION.md) | CLI, native binding and HTTP v2 |
| [Independent client SDKs](docs/guides/client.md) | C++, Python, discovery and client-only packaging |
| [Standalone synth](docs/guides/standalone.md) | Interactive controls and browser UI |
| [Development](docs/DEVELOPMENT.md) | Contribution, build and test workflow |
| [Roadmap](docs/ROADMAP.md) | Planned milestones |
| [Status](docs/STATUS.md) | Latest acceptance and deferred checks |

GRAFITE is developed under [GRAFITE Audio](https://github.com/grafite-audio).
The unified repository retains optional platform backends while public
interfaces mature. Visual identity assets are maintained at
[organization level](https://github.com/grafite-audio/.github/tree/main/profile/assets).
Contributions should preserve modularity, portability, explicit ownership
and bounded real-time processing. See [architecture decisions](docs/decisions/README.md).

## License

GRAFITE is free software distributed under the **GNU Lesser General Public
License, version 3 or later**.

SPDX-License-Identifier: `LGPL-3.0-or-later`

See the `LICENSE` file for the complete license terms.

Copyright (c) 2026 GRAFITE contributors.
