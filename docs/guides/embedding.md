# Embedding the portable core

[Architecture](../ARCHITECTURE.md) · [Packaging contract](../architecture/extensions.md)

The installable core package is header-only and portable. It has no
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
