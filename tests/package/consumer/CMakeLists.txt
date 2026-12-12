cmake_minimum_required(VERSION 3.16)
project(grafite_consumer LANGUAGES CXX)

if(DEFINED GRAFITE_SOURCE)
    add_subdirectory("${GRAFITE_SOURCE}" grafite)
    if(GRAFITE_BUILD_TESTS OR GRAFITE_BUILD_EXAMPLES OR GRAFITE_BUILD_DAEMON
       OR GRAFITE_BUILD_SYNTH OR GRAFITE_BUILD_ALSA OR GRAFITE_BUILD_COREMIDI
       OR GRAFITE_BUILD_COREAUDIO OR GRAFITE_BUILD_TOOLS OR GRAFITE_INSTALL)
        message(FATAL_ERROR "Subproject unexpectedly enables optional targets")
    endif()
    if(TARGET grafited OR TARGET grafite_synth OR TARGET test_engine OR TARGET grafite_coremidi
       OR TARGET grafite_alsa)
        message(FATAL_ERROR "Unexpected application/test/native target")
    endif()
else()
    find_package(grafite "${GRAFITE_VERSION}" EXACT CONFIG REQUIRED COMPONENTS core session
        PATHS "${GRAFITE_PREFIX}" NO_DEFAULT_PATH)
    get_target_property(_includes grafite::core INTERFACE_INCLUDE_DIRECTORIES)
    foreach(_include IN LISTS _includes)
        string(FIND "${_include}" "${GRAFITE_PREFIX}/" _position)
        if(NOT _position EQUAL 0)
            message(FATAL_ERROR "Non-relocatable include: ${_include}")
        endif()
    endforeach()
endif()

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE grafite::session)
add_executable(core_consumer core_only.cpp)
target_link_libraries(core_consumer PRIVATE grafite::core)
enable_testing()
add_test(NAME consumer_runs COMMAND consumer)
add_test(NAME core_consumer_runs COMMAND core_consumer)
