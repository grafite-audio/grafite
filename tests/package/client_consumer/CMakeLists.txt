cmake_minimum_required(VERSION 3.16)
project(independent_client_consumer LANGUAGES CXX)

if(DEFINED GRAFITE_SOURCE)
    set(GRAFITE_CLIENT_ONLY ON CACHE BOOL "")
    set(GRAFITE_BUILD_CLIENT ON CACHE BOOL "")
    set(GRAFITE_INSTALL OFF CACHE BOOL "")
    add_subdirectory("${GRAFITE_SOURCE}" grafite)
else()
    find_package(grafite "${GRAFITE_VERSION}" EXACT CONFIG REQUIRED
        COMPONENTS client OPTIONAL_COMPONENTS core session
        PATHS "${GRAFITE_PREFIX}" NO_DEFAULT_PATH)
    if(grafite_core_FOUND OR grafite_session_FOUND)
        message(FATAL_ERROR "Client-only package advertises DSP/session components")
    endif()
    get_target_property(includes grafite::client INTERFACE_INCLUDE_DIRECTORIES)
    foreach(path IN LISTS includes)
        string(FIND "${path}" "${GRAFITE_PREFIX}/" pos)
        if(NOT pos EQUAL 0)
            message(FATAL_ERROR "Non-relocatable client include: ${path}")
        endif()
    endforeach()
endif()
foreach(target grafite::core grafite::session grafite_core grafite_session
               grafited grafite_synth grafite_alsa grafite_coremidi)
    if(TARGET ${target})
        message(FATAL_ERROR "Unexpected client-only dependency: ${target}")
    endif()
endforeach()
get_target_property(deps grafite::client INTERFACE_LINK_LIBRARIES)
if(deps)
    message(FATAL_ERROR "Unexpected client link dependencies: ${deps}")
endif()

add_executable(external_client main.cpp)
target_link_libraries(external_client PRIVATE grafite::client)
enable_testing()
add_test(NAME independent_client COMMAND "${GRAFITE_PYTHON}"
    "${CMAKE_CURRENT_SOURCE_DIR}/cpp_client_driver.py" $<TARGET_FILE:external_client>)
if(DEFINED GRAFITE_DAEMON AND NOT "${GRAFITE_DAEMON}" STREQUAL "")
    add_test(NAME independent_client_daemon COMMAND "${GRAFITE_PYTHON}"
        "${CMAKE_CURRENT_SOURCE_DIR}/cpp_client_driver.py" $<TARGET_FILE:external_client>
        "${GRAFITE_DAEMON}" "${GRAFITE_FIXTURE}")
endif()
