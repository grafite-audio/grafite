cmake_minimum_required(VERSION 3.16)

function(run_checked)
    execute_process(COMMAND ${ARGV}
        RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT "${code}" STREQUAL "0")
        message(FATAL_ERROR "Command failed (${code}): ${ARGV}\n${out}\n${err}")
    endif()
    message(STATUS "${out}")
endfunction()

set(root "${GRAFITE_BUILD}/package-tests/client-only")
file(REMOVE_RECURSE "${root}")
file(MAKE_DIRECTORY "${root}/source")
set(args -G "${GRAFITE_GENERATOR}" "-DCMAKE_CXX_COMPILER=${GRAFITE_COMPILER}")
set(config_args)
set(ctest_config)
if(NOT "${GRAFITE_CONFIG}" STREQUAL "")
    list(APPEND args "-DCMAKE_BUILD_TYPE=${GRAFITE_CONFIG}")
    list(APPEND config_args --config "${GRAFITE_CONFIG}")
    list(APPEND ctest_config -C "${GRAFITE_CONFIG}")
endif()
if(NOT "${GRAFITE_PLATFORM}" STREQUAL "")
    list(APPEND args -A "${GRAFITE_PLATFORM}")
endif()
if(NOT "${GRAFITE_TOOLSET}" STREQUAL "")
    list(APPEND args -T "${GRAFITE_TOOLSET}")
endif()
# Deliberately configure a fresh producer with no DSP/session targets.
run_checked("${CMAKE_COMMAND}" -S "${GRAFITE_SOURCE}" -B "${root}/producer"
    ${args} -DGRAFITE_CLIENT_ONLY=ON -DGRAFITE_BUILD_CLIENT=ON
    -DGRAFITE_INSTALL=ON -DCMAKE_INSTALL_LIBDIR=lib
    -DCMAKE_INSTALL_INCLUDEDIR=include -DCMAKE_INSTALL_DATADIR=share)
run_checked("${CMAKE_COMMAND}" --build "${root}/producer" ${config_args} --parallel 2)
set(original "${root}/original prefix")
set(prefix "${root}/relocated prefix")
run_checked("${CMAKE_COMMAND}" --install "${root}/producer"
    --prefix "${original}" ${config_args})
file(RENAME "${original}" "${prefix}")
file(GLOB_RECURSE headers RELATIVE "${prefix}/include" "${prefix}/include/*.hpp")
if(NOT "${headers}" STREQUAL "grafite/client/client.hpp")
    message(FATAL_ERROR "Unexpected installed client-only headers: ${headers}")
endif()
file(GLOB_RECURSE archives RELATIVE "${prefix}/lib" "${prefix}/lib/*.a")
if(NOT "${archives}" STREQUAL "libgrafite_client.a")
    message(FATAL_ERROR "Unexpected installed client-only archives: ${archives}")
endif()

# Consumers are copied outside the source checkout. Their only C++
# dependency is the exported or source-embedded client target.
file(COPY "${GRAFITE_SOURCE}/tests/package/client_consumer/CMakeLists.txt"
    "${GRAFITE_SOURCE}/tests/client/cpp_client_driver.py"
    DESTINATION "${root}/source")
configure_file("${GRAFITE_SOURCE}/tests/client/cpp_client.cpp"
    "${root}/source/main.cpp" COPYONLY)
set(common "-DGRAFITE_VERSION=${GRAFITE_VERSION}"
    "-DGRAFITE_PYTHON=${GRAFITE_PYTHON}"
    "-DGRAFITE_DAEMON=${GRAFITE_DAEMON}"
    "-DGRAFITE_FIXTURE=${GRAFITE_SOURCE}/examples/session/polyphonic.session.json")
foreach(mode installed source)
    if(mode STREQUAL "installed")
        set(selector "-DGRAFITE_PREFIX=${prefix}")
    else()
        set(selector "-DGRAFITE_SOURCE=${GRAFITE_SOURCE}")
    endif()
    run_checked("${CMAKE_COMMAND}" -S "${root}/source" -B "${root}/${mode}"
        ${args} ${common} "${selector}")
    run_checked("${CMAKE_COMMAND}" --build "${root}/${mode}" ${config_args} --parallel 2)
    file(GLOB_RECURSE unexpected "${root}/${mode}/*grafite_session.a"
        "${root}/${mode}/*grafite_session.lib")
    if(unexpected)
        message(FATAL_ERROR "Client consumer built session archive")
    endif()
    execute_process(COMMAND "${GRAFITE_CTEST}" ${ctest_config} --output-on-failure
        WORKING_DIRECTORY "${root}/${mode}"
        RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT "${code}" STREQUAL "0")
        message(FATAL_ERROR "External ${mode} client failed: ${out}\n${err}")
    endif()
    message(STATUS "${out}")
endforeach()
if(NOT "${GRAFITE_DAEMON}" STREQUAL "")
    run_checked("${GRAFITE_PYTHON}" -I
        "${GRAFITE_SOURCE}/tests/client/python_client_daemon.py"
        "${GRAFITE_DAEMON}" "${GRAFITE_SOURCE}/examples/session/polyphonic.session.json"
        "${prefix}/share/grafite/python")
endif()
