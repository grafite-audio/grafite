cmake_minimum_required(VERSION 3.16)

project(
    grafite
    VERSION 0.1.0
    DESCRIPTION "General-purpose Real-time Audio Framework"
    LANGUAGES CXX
)

include(cmake/Diagnostics.cmake)

# CMake 3.16-compatible top-level detection (PROJECT_IS_TOP_LEVEL is newer).
set(_grafite_standalone OFF)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(_grafite_standalone ON)
endif()
option(GRAFITE_INSTALL "Install portable GRAFITE CMake package"
    ${_grafite_standalone})
include(GNUInstallDirs)

option(GRAFITE_CLIENT_ONLY "Configure only the independent control SDK" OFF)

# -----------------------------------------------------------------------------
# Independent control SDK (POSIX initially)
# -----------------------------------------------------------------------------

set(_grafite_client_default OFF)
if(UNIX AND (_grafite_standalone OR GRAFITE_CLIENT_ONLY))
    set(_grafite_client_default ON)
endif()
option(GRAFITE_BUILD_CLIENT "Build independent C++ control client" ${_grafite_client_default})
if(GRAFITE_BUILD_CLIENT)
    if(NOT UNIX)
        message(FATAL_ERROR "The C++ client currently requires POSIX sockets")
    endif()
    add_library(grafite_client STATIC src/client/client.cpp src/client/transport.cpp
        src/client/discovery.cpp)
    add_library(grafite::client ALIAS grafite_client)
    set_target_properties(grafite_client PROPERTIES
        EXPORT_NAME client POSITION_INDEPENDENT_CODE ON)
    target_include_directories(grafite_client PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
    target_compile_features(grafite_client PUBLIC cxx_std_20)
    if(NOT _grafite_standalone AND NOT GRAFITE_INSTALL)
        set_target_properties(grafite_client PROPERTIES EXCLUDE_FROM_ALL TRUE)
    endif()
endif()

if(GRAFITE_CLIENT_ONLY)
    if(NOT TARGET grafite_client)
        message(FATAL_ERROR "Client-only mode requires GRAFITE_BUILD_CLIENT on POSIX")
    endif()
    if(GRAFITE_INSTALL)
        include(cmake/Install.cmake)
    endif()
    if(_grafite_warning_flags OR _grafite_sanitizer_flags)
        grafite_apply_diagnostics()
    endif()
    return()
endif()

# -----------------------------------------------------------------------------
# Core library
# -----------------------------------------------------------------------------

add_library(grafite_core INTERFACE)
add_library(grafite::core ALIAS grafite_core)
set_target_properties(grafite_core PROPERTIES EXPORT_NAME core)

target_include_directories(
    grafite_core
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_compile_features(
    grafite_core
    INTERFACE
        cxx_std_20
)


# -----------------------------------------------------------------------------
# Setup-only compiled session codec (S5 measured candidate)
# -----------------------------------------------------------------------------

add_library(grafite_session STATIC src/session/session_codec.cpp)
add_library(grafite::session ALIAS grafite_session)
set_target_properties(grafite_session PROPERTIES
    EXPORT_NAME session POSITION_INDEPENDENT_CODE ON)
target_link_libraries(grafite_session PUBLIC grafite_core)
if(NOT _grafite_standalone AND NOT GRAFITE_INSTALL)
    set_target_properties(grafite_session PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()

# -----------------------------------------------------------------------------
# Tests
# -----------------------------------------------------------------------------

option(GRAFITE_BUILD_TESTS "Build GRAFITE tests" ${_grafite_standalone})

if(GRAFITE_BUILD_TESTS)
    enable_testing()
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME python_client COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/client/test_python_client.py)
        set_tests_properties(python_client PROPERTIES TIMEOUT 20)
        if(TARGET grafite_client)
            add_executable(test_cpp_client tests/client/cpp_client.cpp)
            target_link_libraries(test_cpp_client PRIVATE grafite::client)
            add_test(NAME cpp_client COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/client/cpp_client_driver.py
                $<TARGET_FILE:test_cpp_client>)
            set_tests_properties(cpp_client PROPERTIES TIMEOUT 30)
        endif()
    endif()

    # Keep target names, CTest names and source paths stable. Specialized
    # targets with extra dependencies or arguments retain explicit setup.
    function(grafite_add_core_test name source)
        add_executable(test_${name} "${source}")
        target_link_libraries(test_${name} PRIVATE grafite_core)
        add_test(NAME ${name} COMMAND test_${name})
    endfunction()

    grafite_add_core_test(multi_client_anchor tests/client/test_multi_client_anchor.cpp)

    grafite_add_core_test(audio_robustness tests/io/test_audio_robustness.cpp)

    grafite_add_core_test(output_protection tests/io/test_output_protection.cpp)

    grafite_add_core_test(signal_metrics tests/support/test_signal_metrics.cpp)

    # The replacement allocator is deliberately isolated from sanitizer
    # runtimes and from all production targets.
    if(UNIX AND NOT _grafite_sanitizer_flags)
        grafite_add_core_test(processing_allocations tests/support/test_processing_allocations.cpp)
        target_link_libraries(test_processing_allocations PRIVATE grafite_session)
        set_tests_properties(processing_allocations PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()

    if(GRAFITE_ENABLE_RTSAN)
        grafite_add_core_test(realtime_sanitizer tests/support/test_realtime_sanitizer.cpp)
        set_tests_properties(realtime_sanitizer PROPERTIES
            ENVIRONMENT "RTSAN_OPTIONS=halt_on_error=1")
        add_test(NAME realtime_sanitizer_negative COMMAND ${CMAKE_COMMAND}
            "-DTEST_EXECUTABLE=$<TARGET_FILE:test_realtime_sanitizer>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/support/realtime_negative.cmake")
        set_tests_properties(realtime_sanitizer_negative PROPERTIES TIMEOUT 25)
    endif()

    add_executable(test_check_support tests/support/test_check.cpp)
    target_compile_features(test_check_support PRIVATE cxx_std_20)
    add_test(NAME check_support COMMAND test_check_support
        $<IF:$<CONFIG:Release>,--expect-ndebug,--normal>)
    add_test(NAME check_support_negative COMMAND ${CMAKE_COMMAND}
        "-DTEST_EXECUTABLE=$<TARGET_FILE:test_check_support>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/support/check_negative.cmake")
    set_tests_properties(check_support_negative PROPERTIES TIMEOUT 45)

    grafite_add_core_test(module_registry tests/core/test_module_registry.cpp)

    grafite_add_core_test(graph_definition tests/core/test_graph_definition.cpp)

    grafite_add_core_test(runtime_definition tests/runtime/test_runtime_definition.cpp)

    add_executable(test_native_synth_options tests/io/test_native_synth_options.cpp)
    target_include_directories(test_native_synth_options PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/examples)
    target_link_libraries(test_native_synth_options PRIVATE grafite_core)
    add_test(NAME native_synth_options COMMAND test_native_synth_options)

    grafite_add_core_test(audio_stream_spec tests/io/test_audio_stream_spec.cpp)

    add_executable(test_loopback_config tests/io/test_loopback_config.cpp)
    target_include_directories(test_loopback_config PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/examples)
    target_link_libraries(test_loopback_config PRIVATE grafite_core)
    add_test(NAME loopback_config COMMAND test_loopback_config)

    grafite_add_core_test(input_block_dispatch tests/io/test_input_block_dispatch.cpp)

    grafite_add_core_test(audio_buffer tests/core/test_audio_buffer.cpp)

    grafite_add_core_test(port tests/core/test_port.cpp)

    grafite_add_core_test(event_buffer tests/event/test_event_buffer.cpp)

    grafite_add_core_test(process_context tests/core/test_process_context.cpp)

    grafite_add_core_test(node tests/core/test_node.cpp)

    grafite_add_core_test(graph tests/core/test_graph.cpp)

    grafite_add_core_test(compiled_graph tests/core/test_compiled_graph.cpp)

    grafite_add_core_test(engine tests/core/test_engine.cpp)

    grafite_add_core_test(execution_domain tests/core/test_execution_domain.cpp)

    grafite_add_core_test(execution_domain_multigraph tests/core/test_execution_domain_multigraph.cpp)

    grafite_add_core_test(domain_connections tests/core/test_domain_connections.cpp)

    grafite_add_core_test(domain_execution_plan tests/core/test_domain_execution_plan.cpp)

    grafite_add_core_test(domain_audio_routing tests/core/test_domain_audio_routing.cpp)
    grafite_add_core_test(domain_delayed_routing tests/core/test_domain_delayed_routing.cpp)

    grafite_add_core_test(graph_io tests/core/test_graph_io.cpp)

    grafite_add_core_test(graph_event_io tests/core/test_graph_event_io.cpp)

    grafite_add_core_test(composite_node tests/core/test_composite_node.cpp)

    find_package(Threads REQUIRED)
    grafite_add_core_test(host_config tests/runtime/test_host_config.cpp)
    grafite_add_core_test(native_input_bridge tests/runtime/test_native_input_bridge.cpp)
    target_link_libraries(test_native_input_bridge PRIVATE Threads::Threads)
    set_tests_properties(native_input_bridge PROPERTIES TIMEOUT 20)
    grafite_add_core_test(output_mute tests/runtime/test_output_mute.cpp)
    target_link_libraries(test_output_mute PRIVATE Threads::Threads)
    set_tests_properties(output_mute PROPERTIES TIMEOUT 20)
    add_executable(test_event_ingress tests/io/test_event_ingress.cpp)
    target_link_libraries(test_event_ingress PRIVATE grafite_core Threads::Threads)
    add_test(NAME event_ingress COMMAND test_event_ingress)
    grafite_add_core_test(parameter_control tests/core/test_parameter_control.cpp)
    add_executable(test_timed_midi_input tests/io/test_timed_midi_input.cpp)
    target_link_libraries(test_timed_midi_input PRIVATE grafite_core Threads::Threads)
    add_test(NAME timed_midi_input COMMAND test_timed_midi_input)
    add_executable(test_midi_packet_input tests/io/test_midi_packet_input.cpp)
    target_link_libraries(test_midi_packet_input PRIVATE grafite_core Threads::Threads)
    add_test(NAME midi_packet_input COMMAND test_midi_packet_input)
    add_executable(test_monophonic_voice tests/dsp/test_monophonic_voice.cpp)
    target_include_directories(test_monophonic_voice PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/examples)
    target_link_libraries(test_monophonic_voice PRIVATE grafite_core)
    add_test(NAME monophonic_voice COMMAND test_monophonic_voice)
    grafite_add_core_test(oscillator_waveforms tests/dsp/test_oscillator_waveforms.cpp)
    grafite_add_core_test(noise tests/dsp/test_noise.cpp)
    grafite_add_core_test(signal_enable tests/dsp/test_signal_enable.cpp)
    grafite_add_core_test(frequency_source tests/dsp/test_frequency_source.cpp)
    grafite_add_core_test(pitch_modulation tests/dsp/test_pitch_modulation.cpp)
    grafite_add_core_test(filter_modulation tests/dsp/test_filter_modulation.cpp)
    grafite_add_core_test(linear_ladder tests/dsp/test_linear_ladder.cpp)
    grafite_add_core_test(nonlinear_ladder tests/dsp/test_nonlinear_ladder.cpp)
    grafite_add_core_test(oversampled_ladder tests/dsp/test_oversampled_ladder.cpp)
    grafite_add_core_test(switchable_adsr tests/dsp/test_switchable_adsr.cpp)
    grafite_add_core_test(state_variable_filter tests/dsp/test_state_variable_filter.cpp)
    add_executable(test_modulation tests/dsp/test_modulation.cpp)
    target_include_directories(test_modulation PRIVATE examples)
    target_link_libraries(test_modulation PRIVATE grafite_core)
    add_test(NAME modulation COMMAND test_modulation)
    add_executable(test_midi_controls tests/dsp/test_midi_controls.cpp)
    target_include_directories(test_midi_controls PRIVATE examples)
    target_link_libraries(test_midi_controls PRIVATE grafite_core)
    add_test(NAME midi_controls COMMAND test_midi_controls)
    grafite_add_core_test(polyphonic_voice tests/dsp/test_polyphonic_voice.cpp)
    add_executable(test_polyphonic_synth tests/dsp/test_polyphonic_synth.cpp)
    target_include_directories(test_polyphonic_synth PRIVATE examples)
    target_link_libraries(test_polyphonic_synth PRIVATE grafite_core)
    add_test(NAME polyphonic_synth COMMAND test_polyphonic_synth)
    add_executable(test_shared_voice_parameters tests/dsp/test_shared_voice_parameters.cpp)
    target_include_directories(test_shared_voice_parameters PRIVATE examples)
    target_link_libraries(test_shared_voice_parameters PRIVATE grafite_core Threads::Threads)
    add_test(NAME shared_voice_parameters COMMAND test_shared_voice_parameters)
    add_executable(test_dynamic_synthesis_parameters
        tests/dsp/test_dynamic_synthesis_parameters.cpp)
    target_include_directories(test_dynamic_synthesis_parameters PRIVATE examples)
    target_link_libraries(test_dynamic_synthesis_parameters PRIVATE grafite_core)
    add_test(NAME dynamic_synthesis_parameters COMMAND test_dynamic_synthesis_parameters)
    add_executable(test_parameter_smoothing tests/dsp/test_parameter_smoothing.cpp)
    target_include_directories(test_parameter_smoothing PRIVATE examples)
    target_link_libraries(test_parameter_smoothing PRIVATE grafite_core)
    add_test(NAME parameter_smoothing COMMAND test_parameter_smoothing)
    add_executable(test_state_publication tests/dsp/test_state_publication.cpp)
    target_link_libraries(test_state_publication PRIVATE grafite_core Threads::Threads)
    add_test(NAME state_publication COMMAND test_state_publication)
    grafite_add_core_test(parameter_input tests/io/test_parameter_input.cpp)
    grafite_add_core_test(runtime_host tests/runtime/test_runtime_host.cpp)
    grafite_add_core_test(module_catalog tests/session/test_module_catalog.cpp)
    grafite_add_core_test(session_composition tests/session/test_composition.cpp)
    target_link_libraries(test_session_composition PRIVATE grafite_session)
    grafite_add_core_test(session_voice_composition tests/session/test_voice_composition.cpp)
    target_link_libraries(test_session_voice_composition PRIVATE grafite_session)
    grafite_add_core_test(subtractive_instrument tests/instruments/test_subtractive.cpp)
    target_link_libraries(test_subtractive_instrument PRIVATE grafite_session)
    set_tests_properties(subtractive_instrument PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    grafite_add_core_test(subtractive_characterization
        tests/instruments/test_subtractive_characterization.cpp)
    target_link_libraries(test_subtractive_characterization PRIVATE grafite_session)
    set_tests_properties(subtractive_characterization PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    grafite_add_core_test(subtractive_external
        tests/instruments/test_subtractive_external.cpp)
    target_link_libraries(test_subtractive_external PRIVATE grafite_session)
    set_tests_properties(subtractive_external PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    grafite_add_core_test(subtractive_feedback
        tests/instruments/test_subtractive_feedback.cpp)
    target_link_libraries(test_subtractive_feedback PRIVATE grafite_session)
    set_tests_properties(subtractive_feedback PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    grafite_add_core_test(subtractive_poly tests/instruments/test_subtractive_poly.cpp)
    target_link_libraries(test_subtractive_poly PRIVATE grafite_session)
    set_tests_properties(subtractive_poly PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    grafite_add_core_test(session_definition tests/session/test_session_definition.cpp)
    target_link_libraries(test_session_definition PRIVATE grafite_session)
    grafite_add_core_test(session_delayed_routing
        tests/session/test_session_delayed_routing.cpp)
    target_link_libraries(test_session_delayed_routing PRIVATE grafite_session)
    set_tests_properties(session_delayed_routing PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    grafite_add_core_test(session_serialization tests/session/test_session_serialization.cpp)
    target_link_libraries(test_session_serialization PRIVATE grafite_session)
    grafite_add_core_test(session_preset tests/session/test_preset.cpp)
    target_link_libraries(test_session_preset PRIVATE grafite_session)
    grafite_add_core_test(schema_migration tests/session/test_schema_migration.cpp)
    target_link_libraries(test_schema_migration PRIVATE grafite_session)
    set_tests_properties(schema_migration PROPERTIES TIMEOUT 60
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    set_tests_properties(session_preset PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    set_tests_properties(session_definition PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    set_tests_properties(session_serialization PROPERTIES TIMEOUT 60)
    set_tests_properties(state_publication PROPERTIES TIMEOUT 20)
    grafite_add_core_test(processing_profiler tests/io/test_processing_profiler.cpp)
    set_tests_properties(midi_packet_input PROPERTIES TIMEOUT 20)
    set_tests_properties(timed_midi_input PROPERTIES TIMEOUT 20)
    set_tests_properties(event_ingress PROPERTIES TIMEOUT 20)

    grafite_add_core_test(wav_reader tests/io/test_wav_reader.cpp)

    grafite_add_core_test(wav_writer tests/io/test_wav_writer.cpp)

    grafite_add_core_test(engine_audio_processor tests/io/test_engine_audio_processor.cpp)

    add_executable(
        test_domain_audio_processor
        tests/io/test_domain_audio_processor.cpp
    )

    target_include_directories(
        test_domain_audio_processor
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/examples
    )

    target_link_libraries(
        test_domain_audio_processor
        PRIVATE
            grafite_core
    )

    add_test(
        NAME domain_audio_processor
        COMMAND test_domain_audio_processor
    )

    grafite_add_core_test(planar_output_renderer tests/io/test_planar_output_renderer.cpp)

    find_package(Threads REQUIRED)

    add_executable(
        test_audio_ring_buffer
        tests/io/test_audio_ring_buffer.cpp
    )

    target_link_libraries(
        test_audio_ring_buffer
        PRIVATE
            grafite_core
            Threads::Threads
    )

    add_test(
        NAME audio_ring_buffer
        COMMAND test_audio_ring_buffer
    )

    grafite_add_core_test(linear_resampler tests/io/test_linear_resampler.cpp)

    grafite_add_core_test(multichannel_linear_resampler tests/io/test_multichannel_linear_resampler.cpp)

    grafite_add_core_test(fifo_drift_controller tests/io/test_fifo_drift_controller.cpp)

    grafite_add_core_test(fifo_drift_simulation tests/io/test_fifo_drift_simulation.cpp)

    grafite_add_core_test(fifo_drift_end_to_end tests/io/test_fifo_drift_end_to_end.cpp)

    grafite_add_core_test(channel_routing tests/io/test_channel_routing.cpp)
    grafite_add_core_test(output_channel_router tests/io/test_output_channel_router.cpp)

    grafite_add_core_test(ring_buffer_playback_processor tests/io/test_ring_buffer_playback_processor.cpp)

    add_executable(
        test_ring_buffer_engine_processor
        tests/io/test_ring_buffer_engine_processor.cpp
    )

    target_include_directories(
        test_ring_buffer_engine_processor
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/examples
    )

    target_link_libraries(
        test_ring_buffer_engine_processor
        PRIVATE
            grafite_core
    )

    add_test(
        NAME ring_buffer_engine_processor
        COMMAND test_ring_buffer_engine_processor
    )

    add_executable(
        test_wav_gain
        tests/io/test_wav_gain.cpp
    )

    target_include_directories(
        test_wav_gain
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/examples
    )

    target_link_libraries(
        test_wav_gain
        PRIVATE
            grafite_core
    )

    add_test(
        NAME wav_gain
        COMMAND test_wav_gain
    )


endif()

# -----------------------------------------------------------------------------
# Offline audio example
# -----------------------------------------------------------------------------

option(GRAFITE_BUILD_TOOLS "Build GRAFITE command-line tools" ${_grafite_standalone})
if(GRAFITE_BUILD_TOOLS)
    add_executable(grafite_session_migrate tools/session_migrate.cpp)
    target_link_libraries(grafite_session_migrate PRIVATE grafite_session)
    if(GRAFITE_BUILD_TESTS)
        add_test(NAME schema_migration_cli COMMAND ${CMAKE_COMMAND}
            "-DMIGRATOR=$<TARGET_FILE:grafite_session_migrate>"
            "-DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/tests/session/fixtures/schema1/gain.session.json"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/session/migration_cli.cmake")
        set_tests_properties(schema_migration_cli PROPERTIES TIMEOUT 60)
    endif()
endif()

option(GRAFITE_BUILD_EXAMPLES "Build GRAFITE examples" ${_grafite_standalone})

if(GRAFITE_BUILD_EXAMPLES)
    add_executable(grafite_subtractive_migrate_preset
        examples/instruments/subtractive/migrate_preset.cpp)
    target_link_libraries(grafite_subtractive_migrate_preset PRIVATE grafite_session)
    if(GRAFITE_BUILD_TESTS)
        add_test(NAME subtractive_preset_migration
            COMMAND ${CMAKE_COMMAND}
            "-DMIGRATOR=$<TARGET_FILE:grafite_subtractive_migrate_preset>"
            "-DSESSION=${CMAKE_CURRENT_SOURCE_DIR}/examples/instruments/subtractive/subtractive.session.json"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/instruments/subtractive_preset_migration.cmake")
        set_tests_properties(subtractive_preset_migration PROPERTIES TIMEOUT 60)
    endif()
    add_executable(grafite_polyphony_benchmark examples/polyphony_benchmark.cpp)
    target_link_libraries(grafite_polyphony_benchmark PRIVATE grafite_core)
    if(GRAFITE_BUILD_TESTS)
        add_test(NAME polyphony_benchmark_smoke
            COMMAND grafite_polyphony_benchmark 2 64 48000)
        set_tests_properties(polyphony_benchmark_smoke PROPERTIES TIMEOUT 60)
    endif()
    add_executable(
        grafite_wav_gain
        examples/wav_gain.cpp
    )

    target_link_libraries(
        grafite_wav_gain
        PRIVATE
            grafite_core
    )
endif()

# -----------------------------------------------------------------------------
# Optional native CoreAudio probe (macOS only)
# -----------------------------------------------------------------------------

option(GRAFITE_BUILD_COREAUDIO "Build native CoreAudio components" ${_grafite_standalone})

if(APPLE AND GRAFITE_BUILD_COREAUDIO AND GRAFITE_BUILD_EXAMPLES)
    add_executable(
        grafite_coreaudio_probe
        examples/coreaudio_probe.cpp
    )

    add_executable(
        grafite_coreaudio_sine
        examples/coreaudio_sine.cpp
    )

    add_executable(
        grafite_coreaudio_devices
        examples/coreaudio_devices.cpp
    )

    add_executable(
        grafite_coreaudio_capture
        examples/coreaudio_capture.cpp
    )

    add_executable(
        grafite_coreaudio_loopback
        examples/coreaudio_loopback.cpp
    )

    add_executable(
        grafite_coreaudio_engine_loopback
        examples/coreaudio_engine_loopback.cpp
    )

    target_include_directories(
        grafite_coreaudio_engine_loopback
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/examples
    )

    target_link_libraries(
        grafite_coreaudio_engine_loopback
        PRIVATE
            grafite_core
            "-framework AudioToolbox"
            "-framework CoreAudio"
    )

    target_link_libraries(
        grafite_coreaudio_loopback
        PRIVATE
            grafite_core
            "-framework AudioToolbox"
            "-framework CoreAudio"
    )

    target_link_libraries(
        grafite_coreaudio_capture
        PRIVATE
            grafite_core
            "-framework AudioToolbox"
            "-framework CoreAudio"
    )

    target_link_libraries(
        grafite_coreaudio_devices
        PRIVATE
            grafite_core
            "-framework CoreAudio"
    )

    target_link_libraries(
        grafite_coreaudio_sine
        PRIVATE
            grafite_core
            "-framework AudioToolbox"
            "-framework CoreAudio"
    )

    target_link_libraries(
        grafite_coreaudio_probe
        PRIVATE
            grafite_core
            "-framework AudioToolbox"
            "-framework CoreAudio"
    )
endif()

# -----------------------------------------------------------------------------
# Optional native ALSA PCM support (Linux only)
# -----------------------------------------------------------------------------

option(GRAFITE_BUILD_ALSA "Build native ALSA components" OFF)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND GRAFITE_BUILD_ALSA)
    find_package(ALSA REQUIRED)
    find_package(Threads REQUIRED)
    add_library(grafite_alsa STATIC
        src/backend/alsa/alsa_backend.cpp
        src/backend/alsa/alsa_playback.cpp
        src/backend/alsa/alsa_capture.cpp
        src/backend/alsa/alsa_midi_input.cpp
    )
    target_include_directories(grafite_alsa PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src/backend/alsa
    )
    target_link_libraries(grafite_alsa PUBLIC grafite_core ALSA::ALSA
        Threads::Threads
    )

    if(GRAFITE_BUILD_EXAMPLES)
        add_executable(grafite_alsa_midi_input examples/alsa_midi_input.cpp)
        target_link_libraries(grafite_alsa_midi_input PRIVATE grafite_alsa)
        add_executable(grafite_alsa_midi_synth examples/alsa_midi_synth.cpp)
        target_link_libraries(grafite_alsa_midi_synth PRIVATE grafite_alsa)
        add_executable(grafite_alsa_probe examples/alsa_probe.cpp)
        target_link_libraries(grafite_alsa_probe PRIVATE grafite_alsa)
        add_executable(grafite_alsa_sine examples/alsa_sine.cpp)
        target_link_libraries(grafite_alsa_sine PRIVATE grafite_alsa)
        add_executable(grafite_alsa_engine_sine examples/alsa_engine_sine.cpp)
        target_link_libraries(grafite_alsa_engine_sine PRIVATE grafite_alsa)
        add_executable(grafite_alsa_capture examples/alsa_capture.cpp)
        target_link_libraries(grafite_alsa_capture PRIVATE grafite_alsa)
        add_executable(grafite_alsa_engine_loopback
            examples/alsa_engine_loopback.cpp)
        target_link_libraries(grafite_alsa_engine_loopback PRIVATE grafite_alsa)
        if(GRAFITE_BUILD_TESTS)
            add_test(NAME alsa_engine_sine_null
                COMMAND grafite_alsa_engine_sine null)
            add_test(NAME alsa_domain_sine_null
                COMMAND grafite_alsa_engine_sine null --multigraph)
            set_tests_properties(alsa_engine_sine_null alsa_domain_sine_null
                PROPERTIES TIMEOUT 20)
        endif()
    endif()

    if(GRAFITE_BUILD_TESTS)
        add_executable(test_alsa_midi_message tests/backend/test_alsa_midi_message.cpp)
        target_link_libraries(test_alsa_midi_message PRIVATE grafite_alsa)
        add_test(NAME alsa_midi_message COMMAND test_alsa_midi_message)
        add_executable(test_alsa_pcm tests/backend/test_alsa_pcm.cpp)
        target_link_libraries(test_alsa_pcm PRIVATE grafite_alsa)
        add_test(NAME alsa_pcm COMMAND test_alsa_pcm)
        add_executable(test_alsa_playback tests/backend/test_alsa_playback.cpp)
        target_link_libraries(test_alsa_playback PRIVATE grafite_alsa)
        add_test(NAME alsa_playback COMMAND test_alsa_playback)
        set_tests_properties(alsa_playback PROPERTIES TIMEOUT 20)
        add_executable(test_alsa_capture tests/backend/test_alsa_capture.cpp)
        target_link_libraries(test_alsa_capture PRIVATE grafite_alsa)
        add_test(NAME alsa_capture COMMAND test_alsa_capture)
        set_tests_properties(alsa_capture PROPERTIES TIMEOUT 20)
    endif()
endif()

# -----------------------------------------------------------------------------
# Optional native CoreMIDI support (macOS only)
# -----------------------------------------------------------------------------

option(GRAFITE_BUILD_COREMIDI "Build native CoreMIDI input" ${_grafite_standalone})

if(APPLE AND GRAFITE_BUILD_COREMIDI)
    find_package(Threads REQUIRED)
    add_library(grafite_coremidi STATIC src/backend/coremidi/coremidi_input.cpp)
    target_compile_options(grafite_coremidi PRIVATE -fblocks)
    target_link_libraries(grafite_coremidi PUBLIC grafite_core
        Threads::Threads "-framework CoreMIDI" "-framework CoreFoundation")
    if(GRAFITE_BUILD_EXAMPLES)
        add_executable(grafite_coremidi_input examples/coremidi_input.cpp)
        target_link_libraries(grafite_coremidi_input PRIVATE grafite_coremidi)
        if(GRAFITE_BUILD_COREAUDIO)
            add_executable(grafite_coremidi_synth examples/coremidi_synth.cpp)
            target_link_libraries(grafite_coremidi_synth PRIVATE grafite_coremidi
                "-framework AudioToolbox" "-framework CoreAudio")
        endif()
    endif()
endif()

# -----------------------------------------------------------------------------
# Optional headless host (no GUI or protocol dependencies)
# -----------------------------------------------------------------------------

option(GRAFITE_BUILD_DAEMON "Build grafited headless host" ${_grafite_standalone})
option(GRAFITE_BUILD_SYNTH "Build standalone synth application" ${_grafite_standalone})

if(GRAFITE_BUILD_DAEMON OR GRAFITE_BUILD_SYNTH)
    find_package(Threads REQUIRED)
    function(grafite_configure_service target)
        target_link_libraries(${target} PRIVATE grafite_core Threads::Threads)
        if(UNIX)
            target_compile_definitions(${target} PRIVATE GRAFITED_LOCAL_HTTP)
        endif()
        if(APPLE AND GRAFITE_BUILD_COREAUDIO)
            target_compile_definitions(${target} PRIVATE GRAFITED_COREAUDIO)
            target_link_libraries(${target} PRIVATE
                "-framework AudioToolbox" "-framework CoreAudio")
        endif()
        if(TARGET grafite_alsa)
            target_compile_definitions(${target} PRIVATE GRAFITED_ALSA)
            target_link_libraries(${target} PRIVATE grafite_alsa)
        endif()
    endfunction()
endif()

if(GRAFITE_BUILD_DAEMON)
    add_executable(grafited
        apps/grafited/main.cpp
        apps/grafited/options.cpp
        apps/grafited/session_service.cpp)
    grafite_configure_service(grafited)
    set(GRAFITE_CORDA_SOURCE "" CACHE PATH "Optional grafite-corda checkout for grafited")
    if(GRAFITE_CORDA_SOURCE)
        function(grafite_attach_corda)
            set(CORDA_BUILD_GRAFITE_NODE ON)
            set(CORDA_BUILD_GRAFITE_SESSION ON)
            add_subdirectory("${GRAFITE_CORDA_SOURCE}" corda-provider EXCLUDE_FROM_ALL)
            target_link_libraries(grafited PRIVATE grafite::corda_session)
            target_compile_definitions(grafited PRIVATE GRAFITED_CORDA)
        endfunction()
        grafite_attach_corda()
    else()
        target_link_libraries(grafited PRIVATE grafite_session)
    endif()
    if(TARGET grafite_client AND (GRAFITE_BUILD_EXAMPLES OR GRAFITE_BUILD_TESTS))
        add_executable(grafite_source_controller
            examples/multi_client/source_controller.cpp)
        target_link_libraries(grafite_source_controller PRIVATE grafite::client)
    endif()
    if(TARGET grafite_coremidi)
        target_compile_definitions(grafited PRIVATE GRAFITED_COREMIDI)
        target_link_libraries(grafited PRIVATE grafite_coremidi)
    endif()
    if(GRAFITE_BUILD_TESTS)
        add_executable(test_signal_capture tests/runtime/test_signal_capture.cpp)
        target_link_libraries(test_signal_capture PRIVATE grafite_session Threads::Threads)
        add_test(NAME signal_capture COMMAND test_signal_capture
            ${CMAKE_CURRENT_SOURCE_DIR}/examples/session/multi_client.session.json)
        set_tests_properties(signal_capture PROPERTIES TIMEOUT 20)
        add_executable(test_session_sources tests/runtime/test_session_sources.cpp)
        target_link_libraries(test_session_sources PRIVATE grafite_session Threads::Threads)
        add_test(NAME session_sources COMMAND test_session_sources
            ${CMAKE_CURRENT_SOURCE_DIR}/examples/session/polyphonic.session.json)
        set_tests_properties(session_sources PROPERTIES TIMEOUT 20)
        add_executable(test_session_control tests/runtime/test_session_control.cpp)
        target_link_libraries(test_session_control PRIVATE grafite_session Threads::Threads)
        add_test(NAME session_control COMMAND test_session_control
            ${CMAKE_CURRENT_SOURCE_DIR}/examples/session/polyphonic.session.json
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/session/fixtures/dynamic_oscillator.session.json
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/session/fixtures/noise.session.json)
        set_tests_properties(session_control PROPERTIES TIMEOUT 20)
        add_test(NAME grafited_noise_smoke COMMAND grafited
            --backend=null --no-listen --no-midi --seconds=1
            --session=${CMAKE_CURRENT_SOURCE_DIR}/tests/session/fixtures/noise.session.json)
        set_tests_properties(grafited_noise_smoke PROPERTIES TIMEOUT 20)
        add_test(NAME grafited_session_smoke COMMAND grafited
            --backend=null --seconds=1
            --session=${CMAKE_CURRENT_SOURCE_DIR}/examples/session/monophonic.session.json)
        set_tests_properties(grafited_session_smoke PROPERTIES TIMEOUT 20)
        add_test(NAME grafited_polyphonic_session_smoke COMMAND grafited
            --backend=null --seconds=1
            --session=${CMAKE_CURRENT_SOURCE_DIR}/examples/session/polyphonic.session.json)
        set_tests_properties(grafited_polyphonic_session_smoke PROPERTIES TIMEOUT 20)
        add_test(NAME grafited_subtractive_smoke COMMAND grafited
            --backend=null --no-listen --no-midi --seconds=1
            --session=${CMAKE_CURRENT_SOURCE_DIR}/examples/instruments/subtractive/subtractive.session.json)
        set_tests_properties(grafited_subtractive_smoke PROPERTIES TIMEOUT 20)
        add_test(NAME grafited_requires_session COMMAND grafited --backend=null --seconds=1)
        set_tests_properties(grafited_requires_session PROPERTIES WILL_FAIL TRUE TIMEOUT 20)
        if(UNIX)
            find_package(Python3 QUIET COMPONENTS Interpreter)
            if(Python3_Interpreter_FOUND)
                add_test(NAME grafited_delayed_session COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/runtime/grafited_delayed_session.py
                    $<TARGET_FILE:grafited>
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/session/fixtures/delayed_route.session.json)
                set_tests_properties(grafited_delayed_session PROPERTIES TIMEOUT 30)
                add_test(NAME grafited_capture COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/runtime/grafited_capture.py
                    $<TARGET_FILE:grafited>
                    ${CMAKE_CURRENT_SOURCE_DIR}/examples/session/multi_client.session.json)
                set_tests_properties(grafited_capture PROPERTIES TIMEOUT 60)
                add_test(NAME grafited_session_http
                    COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/runtime/grafited_session.py
                    $<TARGET_FILE:grafited>
                    ${CMAKE_CURRENT_SOURCE_DIR}/examples/session/monophonic.session.json)
                set_tests_properties(grafited_session_http PROPERTIES TIMEOUT 40)
                add_test(NAME grafited_polyphonic_session_http
                    COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/runtime/grafited_session.py
                    $<TARGET_FILE:grafited>
                    ${CMAKE_CURRENT_SOURCE_DIR}/examples/session/polyphonic.session.json)
                set_tests_properties(grafited_polyphonic_session_http PROPERTIES TIMEOUT 40)
                add_test(NAME python_client_daemon
                    COMMAND ${Python3_EXECUTABLE} -I
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/client/python_client_daemon.py
                    $<TARGET_FILE:grafited>
                    ${CMAKE_CURRENT_SOURCE_DIR}/examples/session/polyphonic.session.json)
                set_tests_properties(python_client_daemon PROPERTIES TIMEOUT 30)
                add_test(NAME subtractive_poly_daemon
                    COMMAND ${Python3_EXECUTABLE} -I
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/instruments/subtractive_poly_daemon.py
                    $<TARGET_FILE:grafited>
                    ${CMAKE_CURRENT_SOURCE_DIR}/examples/instruments/subtractive/subtractive_poly.session.json)
                set_tests_properties(subtractive_poly_daemon PROPERTIES TIMEOUT 60)
                add_test(NAME subtractive_poly_definition
                    COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/examples/instruments/subtractive/generate_poly_session.py --check)
                set_tests_properties(subtractive_poly_definition PROPERTIES TIMEOUT 20)
                add_test(NAME subtractive_controller
                    COMMAND ${Python3_EXECUTABLE} -I
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/instruments/test_subtractive_controller.py)
                set_tests_properties(subtractive_controller PROPERTIES TIMEOUT 20)
                add_test(NAME subtractive_controller_daemon
                    COMMAND ${Python3_EXECUTABLE} -I
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/instruments/subtractive_controller_daemon.py
                    --daemon $<TARGET_FILE:grafited>)
                set_tests_properties(subtractive_controller_daemon PROPERTIES TIMEOUT 190)
                add_test(NAME subtractive_panel
                    COMMAND ${Python3_EXECUTABLE} -I
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/instruments/test_subtractive_panel.py
                    --daemon $<TARGET_FILE:grafited>)
                set_tests_properties(subtractive_panel PROPERTIES TIMEOUT 90)
                if(TARGET test_cpp_client)
                    add_test(NAME cpp_client_daemon COMMAND ${Python3_EXECUTABLE}
                        ${CMAKE_CURRENT_SOURCE_DIR}/tests/client/cpp_client_driver.py
                        $<TARGET_FILE:test_cpp_client> $<TARGET_FILE:grafited>
                        ${CMAKE_CURRENT_SOURCE_DIR}/examples/session/polyphonic.session.json)
                    set_tests_properties(cpp_client_daemon PROPERTIES TIMEOUT 30)
                endif()
                if(TARGET grafite_source_controller)
                    add_test(NAME multi_client_demo COMMAND ${Python3_EXECUTABLE}
                        ${CMAKE_CURRENT_SOURCE_DIR}/examples/multi_client/run_demo.py
                        --daemon $<TARGET_FILE:grafited>
                        --source $<TARGET_FILE:grafite_source_controller>)
                    set_tests_properties(multi_client_demo PROPERTIES TIMEOUT 90)
                endif()
                add_test(NAME grafited_discovery
                    COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/runtime/local_discovery.py
                    $<TARGET_FILE:grafited> grafited
                    ${CMAKE_CURRENT_SOURCE_DIR}/examples/session/monophonic.session.json
                    ${CMAKE_CURRENT_SOURCE_DIR}/examples/session/sessionctl.py)
                set_tests_properties(grafited_discovery PROPERTIES TIMEOUT 40)
            endif()
        endif()
    endif()
endif()

if(GRAFITE_BUILD_SYNTH)
    add_executable(grafite_synth
        apps/synth/main.cpp
        apps/synth/options.cpp
        apps/synth/service.cpp
        apps/synth/control.cpp
        apps/synth/self_test.cpp)
    grafite_configure_service(grafite_synth)
    if(APPLE AND GRAFITE_BUILD_COREAUDIO AND TARGET grafite_coremidi)
        target_compile_definitions(grafite_synth PRIVATE GRAFITED_COREMIDI)
        target_link_libraries(grafite_synth PRIVATE grafite_coremidi)
    endif()
    if(UNIX)
        # Only the standalone application embeds the frontend.
        set(grafite_synth_web_dir "${CMAKE_CURRENT_SOURCE_DIR}/apps/synth/web")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
            "${grafite_synth_web_dir}/index.html"
            "${grafite_synth_web_dir}/synth.css"
            "${grafite_synth_web_dir}/synth.js")
        file(READ "${grafite_synth_web_dir}/index.html" GRAFITED_WEB_HTML)
        file(READ "${grafite_synth_web_dir}/synth.css" GRAFITED_WEB_CSS)
        file(READ "${grafite_synth_web_dir}/synth.js" GRAFITED_WEB_JS)
        configure_file("${grafite_synth_web_dir}/web_assets.hpp.in"
            "${CMAKE_CURRENT_BINARY_DIR}/generated/web_assets.hpp" @ONLY)
        target_include_directories(grafite_synth PRIVATE
            "${CMAKE_CURRENT_BINARY_DIR}/generated")
    endif()
    if(GRAFITE_BUILD_TESTS)
        # Keep historical regression names so existing test selectors work.
        grafite_add_core_test(grafited_panic tests/runtime/test_grafited_panic.cpp)
        target_link_libraries(test_grafited_panic PRIVATE Threads::Threads)
        set_tests_properties(grafited_panic PROPERTIES TIMEOUT 30)
        if(UNIX)
            find_package(Python3 QUIET COMPONENTS Interpreter)
            if(Python3_Interpreter_FOUND)
                add_test(NAME grafited_local_http
                    COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/runtime/grafited_http.py
                    $<TARGET_FILE:grafite_synth>)
                set_tests_properties(grafited_local_http PROPERTIES TIMEOUT 30)
                add_test(NAME grafite_synth_discovery
                    COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/runtime/local_discovery.py
                    $<TARGET_FILE:grafite_synth> grafite_synth unused
                    ${CMAKE_CURRENT_SOURCE_DIR}/examples/session/sessionctl.py)
                set_tests_properties(grafite_synth_discovery PROPERTIES TIMEOUT 40)
            endif()
        endif()
        find_program(GRAFITE_NODE_EXECUTABLE NAMES node nodejs)
        if(GRAFITE_NODE_EXECUTABLE)
            add_test(NAME grafited_web_controller
                COMMAND ${GRAFITE_NODE_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/runtime/grafited_web.cjs)
            set_tests_properties(grafited_web_controller PROPERTIES TIMEOUT 20)
        endif()
        add_test(NAME grafited_self_test COMMAND grafite_synth --self-test)
        add_test(NAME grafited_multigraph_self_test COMMAND grafite_synth
            --self-test-multigraph)
        add_test(NAME grafited_null_smoke COMMAND grafite_synth
            --backend=null --seconds=1 --demo --state)
        add_test(NAME grafited_output_protection_off COMMAND grafite_synth
            --backend=null --seconds=1 --demo --output-protection=off)
        add_test(NAME grafited_reject_conflicting_producers COMMAND grafite_synth
            --backend=null --demo --midi=0)
        set_tests_properties(grafited_reject_conflicting_producers
            PROPERTIES WILL_FAIL TRUE)
        set_tests_properties(grafited_self_test grafited_multigraph_self_test
            grafited_null_smoke grafited_output_protection_off
            grafited_reject_conflicting_producers PROPERTIES TIMEOUT 20)
    endif()
endif()

if(GRAFITE_BUILD_TESTS AND UNIX AND (GRAFITE_BUILD_DAEMON OR GRAFITE_BUILD_SYNTH))
    grafite_add_core_test(local_http_resilience tests/runtime/test_local_http.cpp)
    set_tests_properties(local_http_resilience PROPERTIES TIMEOUT 20)
endif()

if(GRAFITE_INSTALL)
    include(cmake/Install.cmake)
endif()

# Independent consumer projects validate both usage modes. Skip execution
# when cross-compiling; the ordinary CTest suite also needs a runner.
if(GRAFITE_BUILD_TESTS AND NOT CMAKE_CROSSCOMPILING)
    string(JOIN " " _grafite_consumer_sanitizer_flags ${_grafite_sanitizer_link_flags})
    function(grafite_add_consumer_test mode)
        add_test(NAME ${mode}_consumer COMMAND ${CMAKE_COMMAND}
            "-DGRAFITE_MODE=${mode}"
            "-DGRAFITE_SOURCE=${CMAKE_CURRENT_SOURCE_DIR}"
            "-DGRAFITE_BUILD=${CMAKE_CURRENT_BINARY_DIR}"
            "-DGRAFITE_GENERATOR=${CMAKE_GENERATOR}"
            "-DGRAFITE_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
            "-DGRAFITE_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
            "-DGRAFITE_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DGRAFITE_CONFIG=$<CONFIG>"
            "-DGRAFITE_VERSION=${PROJECT_VERSION}"
            "-DGRAFITE_CTEST=${CMAKE_CTEST_COMMAND}"
            "-DGRAFITE_CONSUMER_SANITIZER_FLAGS=${_grafite_consumer_sanitizer_flags}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/package/consumer_test.cmake")
        set_tests_properties(${mode}_consumer PROPERTIES TIMEOUT 180)
    endfunction()
    if(GRAFITE_INSTALL)
        grafite_add_consumer_test(installed)
    endif()
    grafite_add_consumer_test(subproject)
    if(TARGET grafite_client AND Python3_Interpreter_FOUND)
        set(_client_daemon "")
        if(TARGET grafited)
            set(_client_daemon "$<TARGET_FILE:grafited>")
        endif()
        add_test(NAME client_only_consumer COMMAND ${CMAKE_COMMAND}
            "-DGRAFITE_SOURCE=${CMAKE_CURRENT_SOURCE_DIR}"
            "-DGRAFITE_BUILD=${CMAKE_CURRENT_BINARY_DIR}"
            "-DGRAFITE_GENERATOR=${CMAKE_GENERATOR}"
            "-DGRAFITE_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
            "-DGRAFITE_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
            "-DGRAFITE_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DGRAFITE_CONFIG=$<CONFIG>"
            "-DGRAFITE_VERSION=${PROJECT_VERSION}"
            "-DGRAFITE_CTEST=${CMAKE_CTEST_COMMAND}"
            "-DGRAFITE_PYTHON=${Python3_EXECUTABLE}"
            "-DGRAFITE_DAEMON=${_client_daemon}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/package/client_consumer_test.cmake")
        set_tests_properties(client_only_consumer PROPERTIES TIMEOUT 180)
        if(TARGET grafited)
            add_test(NAME python_client_wheel COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/client/python_client_wheel.py
                $<TARGET_FILE:grafited>
                ${CMAKE_CURRENT_SOURCE_DIR}/examples/session/polyphonic.session.json)
            set_tests_properties(python_client_wheel PROPERTIES
                TIMEOUT 120 SKIP_RETURN_CODE 77)
        endif()
    endif()
endif()

# Apply internal diagnostics to concrete targets, not the public interface.
if(_grafite_warning_flags OR _grafite_sanitizer_flags)
    grafite_apply_diagnostics()
endif()
