cmake_minimum_required(VERSION 3.16)

function(run_checked)
    execute_process(COMMAND ${ARGV}
        RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT "${code}" STREQUAL "0")
        message(FATAL_ERROR "Command failed (${code}): ${ARGV}\n${out}\n${err}")
    endif()
    message(STATUS "${out}")
endfunction()

if(NOT GRAFITE_MODE MATCHES "^(installed|subproject)$")
    message(FATAL_ERROR "Unknown consumer test mode")
endif()
set(root "${GRAFITE_BUILD}/package-tests/${GRAFITE_MODE}")
file(REMOVE_RECURSE "${root}")
file(MAKE_DIRECTORY "${root}")

set(args -G "${GRAFITE_GENERATOR}"
    "-DCMAKE_CXX_COMPILER=${GRAFITE_COMPILER}"
    "-DGRAFITE_VERSION=${GRAFITE_VERSION}")
if(NOT "${GRAFITE_PLATFORM}" STREQUAL "")
    list(APPEND args -A "${GRAFITE_PLATFORM}")
endif()
if(NOT "${GRAFITE_TOOLSET}" STREQUAL "")
    list(APPEND args -T "${GRAFITE_TOOLSET}")
endif()
set(config_args)
set(ctest_config)
if(NOT "${GRAFITE_CONFIG}" STREQUAL "")
    list(APPEND config_args --config "${GRAFITE_CONFIG}")
    list(APPEND ctest_config -C "${GRAFITE_CONFIG}")
    list(APPEND args "-DCMAKE_BUILD_TYPE=${GRAFITE_CONFIG}")
endif()

if(GRAFITE_MODE STREQUAL "installed")
    set(original "${root}/original prefix")
    set(prefix "${root}/relocated prefix")
    run_checked("${CMAKE_COMMAND}" --install "${GRAFITE_BUILD}"
        --prefix "${original}" ${config_args})
    file(RENAME "${original}" "${prefix}")
    list(APPEND args "-DGRAFITE_PREFIX=${prefix}")
else()
    list(APPEND args "-DGRAFITE_SOURCE=${GRAFITE_SOURCE}")
endif()

# An instrumented static archive needs the same sanitizer runtime in
# the test executable. Do not export project diagnostic flags to users.
if(NOT "${GRAFITE_CONSUMER_SANITIZER_FLAGS}" STREQUAL "")
    list(APPEND args "-DCMAKE_CXX_FLAGS=${GRAFITE_CONSUMER_SANITIZER_FLAGS}")
endif()

# Copy consumers outside the source checkout. Configure a separate
# core-only project first, then the session consumer project. The latter
# retains its historical build directory for the B6 benchmark.
file(COPY "${GRAFITE_SOURCE}/tests/package/consumer/"
    DESTINATION "${root}/source")
run_checked("${CMAKE_COMMAND}" -S "${root}/source"
    -B "${root}/core-build" ${args} -DGRAFITE_CORE_ONLY_CONSUMER=ON)
run_checked("${CMAKE_COMMAND}" --build "${root}/core-build" ${config_args})
if(GRAFITE_MODE STREQUAL "subproject")
    file(GLOB_RECURSE session_archives
        "${root}/core-build/*grafite_session.a"
        "${root}/core-build/*grafite_session.lib")
    if(session_archives)
        message(FATAL_ERROR "Core-only embedding built the session archive")
    endif()
endif()
execute_process(COMMAND "${GRAFITE_CTEST}" ${ctest_config} --output-on-failure
    WORKING_DIRECTORY "${root}/core-build"
    RESULT_VARIABLE core_code OUTPUT_VARIABLE core_out ERROR_VARIABLE core_err)
if(NOT "${core_code}" STREQUAL "0")
    message(FATAL_ERROR "Core consumer failed: ${core_out}\n${core_err}")
endif()
message(STATUS "${core_out}")

run_checked("${CMAKE_COMMAND}" -S "${root}/source"
    -B "${root}/build" ${args} -DGRAFITE_CORE_ONLY_CONSUMER=OFF)
run_checked("${CMAKE_COMMAND}" --build "${root}/build" ${config_args})
execute_process(COMMAND "${GRAFITE_CTEST}" ${ctest_config} --output-on-failure
    WORKING_DIRECTORY "${root}/build"
    RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT "${code}" STREQUAL "0")
    message(FATAL_ERROR "Consumer failed: ${out}\n${err}")
endif()
message(STATUS "${out}")
