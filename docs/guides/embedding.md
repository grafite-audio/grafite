# Embedding the portable core

[Architecture](../ARCHITECTURE.md) · [Packaging contract](../architecture/extensions.md)

The portable core remains header-only. Consumers using JSON codecs or
schema migration link the static grafite::session archive instead. Neither
has a daemon, GUI or platform SDK dependency. Build optional native backends
from the source repository for now.

```sh
cmake -S . -B build-package \
    -DCMAKE_BUILD_TYPE=Release \
    -DGRAFITE_BUILD_TESTS=OFF \
    -DGRAFITE_BUILD_EXAMPLES=OFF \
    -DGRAFITE_BUILD_TOOLS=OFF \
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
# For session/preset JSON and schema migration instead:
# target_link_libraries(my_audio_app PRIVATE grafite::session)
```

Configure the consumer with `-DCMAKE_PREFIX_PATH=/path/to/_install`.
C++20 and the include directory propagate from the target. For source
embedding, use `add_subdirectory(path/to/grafite)` and the same target.
The session archive links core transitively. The pre-1.0 package matches
the exact project version and retains CMake's pointer-width check; use
matching target architecture, compatible compiler, standard library and
build settings. No stable API or ABI is promised. Relative GNUInstallDirs destinations permit relocation.
Native backend headers/targets and applications are not part of this first
portable install. The `installed_consumer` and `subproject_consumer`
CTest regressions exercise both paths independently.

For clients that only control an existing daemon, use [the independent client guide](client.md) and GRAFITE_CLIENT_ONLY instead of building the portable DSP package.
