cmake_minimum_required(VERSION 3.16)

project(
    grafite
    VERSION 0.1.0
    DESCRIPTION "General-purpose Real-time Audio Framework"
    LANGUAGES CXX
)

include(cmake/Diagnostics.cmake)

# -----------------------------------------------------------------------------
# Core library
# -----------------------------------------------------------------------------

add_library(grafite_core INTERFACE)

target_include_directories(
    grafite_core
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(
    grafite_core
    INTERFACE
        cxx_std_20
)


# -----------------------------------------------------------------------------
# Tests
# -----------------------------------------------------------------------------

option(GRAFITE_BUILD_TESTS "Build GRAFITE tests" ON)

if(GRAFITE_BUILD_TESTS)
    enable_testing()

    add_executable(test_audio_robustness tests/io/test_audio_robustness.cpp)
    target_link_libraries(test_audio_robustness PRIVATE grafite_core)
    add_test(NAME audio_robustness COMMAND test_audio_robustness)

    add_executable(test_output_protection tests/io/test_output_protection.cpp)
    target_link_libraries(test_output_protection PRIVATE grafite_core)
    add_test(NAME output_protection COMMAND test_output_protection)

    add_executable(test_signal_metrics tests/support/test_signal_metrics.cpp)
    target_link_libraries(test_signal_metrics PRIVATE grafite_core)
    add_test(NAME signal_metrics COMMAND test_signal_metrics)

    # The replacement allocator is deliberately isolated from sanitizer
    # runtimes and from all production targets.
    if(UNIX AND NOT _grafite_sanitizer_flags)
        add_executable(test_processing_allocations
            tests/support/test_processing_allocations.cpp)
        target_link_libraries(test_processing_allocations PRIVATE grafite_core)
        add_test(NAME processing_allocations COMMAND test_processing_allocations)
    endif()

    if(GRAFITE_ENABLE_RTSAN)
        add_executable(test_realtime_sanitizer
            tests/support/test_realtime_sanitizer.cpp)
        target_link_libraries(test_realtime_sanitizer PRIVATE grafite_core)
        add_test(NAME realtime_sanitizer COMMAND test_realtime_sanitizer)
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

    add_executable(test_module_registry tests/core/test_module_registry.cpp)
    target_link_libraries(test_module_registry PRIVATE grafite_core)
    add_test(NAME module_registry COMMAND test_module_registry)

    add_executable(test_graph_definition tests/core/test_graph_definition.cpp)
    target_link_libraries(test_graph_definition PRIVATE grafite_core)
    add_test(NAME graph_definition COMMAND test_graph_definition)

    add_executable(test_runtime_definition tests/runtime/test_runtime_definition.cpp)
    target_link_libraries(test_runtime_definition PRIVATE grafite_core)
    add_test(NAME runtime_definition COMMAND test_runtime_definition)

    add_executable(test_native_synth_options tests/io/test_native_synth_options.cpp)
    target_include_directories(test_native_synth_options PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/examples)
    target_link_libraries(test_native_synth_options PRIVATE grafite_core)
    add_test(NAME native_synth_options COMMAND test_native_synth_options)

    add_executable(test_audio_stream_spec tests/io/test_audio_stream_spec.cpp)
    target_link_libraries(test_audio_stream_spec PRIVATE grafite_core)
    add_test(NAME audio_stream_spec COMMAND test_audio_stream_spec)

    add_executable(test_loopback_config tests/io/test_loopback_config.cpp)
    target_include_directories(test_loopback_config PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/examples)
    target_link_libraries(test_loopback_config PRIVATE grafite_core)
    add_test(NAME loopback_config COMMAND test_loopback_config)

    add_executable(test_input_block_dispatch
        tests/io/test_input_block_dispatch.cpp)
    target_link_libraries(test_input_block_dispatch PRIVATE grafite_core)
    add_test(NAME input_block_dispatch COMMAND test_input_block_dispatch)

    add_executable(
        test_audio_buffer
        tests/core/test_audio_buffer.cpp
    )

    target_link_libraries(
        test_audio_buffer
        PRIVATE
            grafite_core
    )

    add_test(
        NAME audio_buffer
        COMMAND test_audio_buffer
    )

    add_executable(
        test_port
        tests/core/test_port.cpp
    )

    target_link_libraries(
        test_port
        PRIVATE
            grafite_core
    )

    add_test(
        NAME port
        COMMAND test_port
    )

    add_executable(
        test_event_buffer
        tests/event/test_event_buffer.cpp
    )

    target_link_libraries(
        test_event_buffer
        PRIVATE
            grafite_core
    )

    add_test(
        NAME event_buffer
        COMMAND test_event_buffer
    )

    add_executable(
        test_process_context
        tests/core/test_process_context.cpp
    )

    target_link_libraries(
        test_process_context
        PRIVATE
            grafite_core
    )

    add_test(
        NAME process_context
        COMMAND test_process_context
    )

    add_executable(
        test_node
        tests/core/test_node.cpp
    )

    target_link_libraries(
        test_node
        PRIVATE
            grafite_core
    )

    add_test(
        NAME node
        COMMAND test_node
    )

    add_executable(
        test_graph
        tests/core/test_graph.cpp
    )

    target_link_libraries(
        test_graph
        PRIVATE
            grafite_core
    )

    add_test(
        NAME graph
        COMMAND test_graph
    )

    add_executable(
        test_compiled_graph
        tests/core/test_compiled_graph.cpp
    )

    target_link_libraries(
        test_compiled_graph
        PRIVATE
            grafite_core
    )

    add_test(
        NAME compiled_graph
        COMMAND test_compiled_graph
    )

    add_executable(
        test_engine
        tests/core/test_engine.cpp
    )

    target_link_libraries(
        test_engine
        PRIVATE
            grafite_core
    )

    add_test(
        NAME engine
        COMMAND test_engine
    )

    add_executable(
        test_execution_domain
        tests/core/test_execution_domain.cpp
    )

    target_link_libraries(
        test_execution_domain
        PRIVATE
            grafite_core
    )

    add_test(
        NAME execution_domain
        COMMAND test_execution_domain
    )

    add_executable(
        test_execution_domain_multigraph
        tests/core/test_execution_domain_multigraph.cpp
    )

    target_link_libraries(
        test_execution_domain_multigraph
        PRIVATE
            grafite_core
    )

    add_test(
        NAME execution_domain_multigraph
        COMMAND test_execution_domain_multigraph
    )

    add_executable(
        test_domain_connections
        tests/core/test_domain_connections.cpp
    )

    target_link_libraries(
        test_domain_connections
        PRIVATE
            grafite_core
    )

    add_test(
        NAME domain_connections
        COMMAND test_domain_connections
    )

    add_executable(
        test_domain_execution_plan
        tests/core/test_domain_execution_plan.cpp
    )

    target_link_libraries(
        test_domain_execution_plan
        PRIVATE
            grafite_core
    )

    add_test(
        NAME domain_execution_plan
        COMMAND test_domain_execution_plan
    )

    add_executable(
        test_domain_audio_routing
        tests/core/test_domain_audio_routing.cpp
    )

    target_link_libraries(
        test_domain_audio_routing
        PRIVATE
            grafite_core
    )

    add_test(
        NAME domain_audio_routing
        COMMAND test_domain_audio_routing
    )

    add_executable(
        test_graph_io
        tests/core/test_graph_io.cpp
    )

    target_link_libraries(
        test_graph_io
        PRIVATE
            grafite_core
    )

    add_test(
        NAME graph_io
        COMMAND test_graph_io
    )

    add_executable(
        test_graph_event_io
        tests/core/test_graph_event_io.cpp
    )
    target_link_libraries(test_graph_event_io PRIVATE grafite_core)
    add_test(NAME graph_event_io COMMAND test_graph_event_io)

    add_executable(test_composite_node tests/core/test_composite_node.cpp)
    target_link_libraries(test_composite_node PRIVATE grafite_core)
    add_test(NAME composite_node COMMAND test_composite_node)

    find_package(Threads REQUIRED)
    add_executable(test_event_ingress tests/io/test_event_ingress.cpp)
    target_link_libraries(test_event_ingress PRIVATE grafite_core Threads::Threads)
    add_test(NAME event_ingress COMMAND test_event_ingress)
    add_executable(test_parameter_control tests/core/test_parameter_control.cpp)
    target_link_libraries(test_parameter_control PRIVATE grafite_core)
    add_test(NAME parameter_control COMMAND test_parameter_control)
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
    add_executable(test_oscillator_waveforms tests/dsp/test_oscillator_waveforms.cpp)
    target_link_libraries(test_oscillator_waveforms PRIVATE grafite_core)
    add_test(NAME oscillator_waveforms COMMAND test_oscillator_waveforms)
    add_executable(test_state_variable_filter tests/dsp/test_state_variable_filter.cpp)
    target_link_libraries(test_state_variable_filter PRIVATE grafite_core)
    add_test(NAME state_variable_filter COMMAND test_state_variable_filter)
    add_executable(test_modulation tests/dsp/test_modulation.cpp)
    target_include_directories(test_modulation PRIVATE examples)
    target_link_libraries(test_modulation PRIVATE grafite_core)
    add_test(NAME modulation COMMAND test_modulation)
    add_executable(test_midi_controls tests/dsp/test_midi_controls.cpp)
    target_include_directories(test_midi_controls PRIVATE examples)
    target_link_libraries(test_midi_controls PRIVATE grafite_core)
    add_test(NAME midi_controls COMMAND test_midi_controls)
    add_executable(test_polyphonic_voice tests/dsp/test_polyphonic_voice.cpp)
    target_link_libraries(test_polyphonic_voice PRIVATE grafite_core)
    add_test(NAME polyphonic_voice COMMAND test_polyphonic_voice)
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
    add_executable(test_parameter_input tests/io/test_parameter_input.cpp)
    target_link_libraries(test_parameter_input PRIVATE grafite_core)
    add_test(NAME parameter_input COMMAND test_parameter_input)
    add_executable(test_runtime_host tests/runtime/test_runtime_host.cpp)
    target_link_libraries(test_runtime_host PRIVATE grafite_core)
    add_test(NAME runtime_host COMMAND test_runtime_host)
    set_tests_properties(state_publication PROPERTIES TIMEOUT 20)
    add_executable(test_processing_profiler tests/io/test_processing_profiler.cpp)
    target_link_libraries(test_processing_profiler PRIVATE grafite_core)
    add_test(NAME processing_profiler COMMAND test_processing_profiler)
    set_tests_properties(midi_packet_input PROPERTIES TIMEOUT 20)
    set_tests_properties(timed_midi_input PROPERTIES TIMEOUT 20)
    set_tests_properties(event_ingress PROPERTIES TIMEOUT 20)

    add_executable(
        test_wav_reader
        tests/io/test_wav_reader.cpp
    )

    target_link_libraries(
        test_wav_reader
        PRIVATE
            grafite_core
    )

    add_test(
        NAME wav_reader
        COMMAND test_wav_reader
    )

    add_executable(
        test_wav_writer
        tests/io/test_wav_writer.cpp
    )

    target_link_libraries(
        test_wav_writer
        PRIVATE
            grafite_core
    )

    add_test(
        NAME wav_writer
        COMMAND test_wav_writer
    )

    add_executable(
        test_engine_audio_processor
        tests/io/test_engine_audio_processor.cpp
    )

    target_link_libraries(
        test_engine_audio_processor
        PRIVATE
            grafite_core
    )

    add_test(
        NAME engine_audio_processor
        COMMAND test_engine_audio_processor
    )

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

    add_executable(
        test_planar_output_renderer
        tests/io/test_planar_output_renderer.cpp
    )

    target_link_libraries(
        test_planar_output_renderer
        PRIVATE
            grafite_core
    )

    add_test(
        NAME planar_output_renderer
        COMMAND test_planar_output_renderer
    )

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

    add_executable(
        test_linear_resampler
        tests/io/test_linear_resampler.cpp
    )

    target_link_libraries(
        test_linear_resampler
        PRIVATE
            grafite_core
    )

    add_test(
        NAME linear_resampler
        COMMAND test_linear_resampler
    )

    add_executable(
        test_multichannel_linear_resampler
        tests/io/test_multichannel_linear_resampler.cpp
    )

    target_link_libraries(
        test_multichannel_linear_resampler
        PRIVATE
            grafite_core
    )

    add_test(
        NAME multichannel_linear_resampler
        COMMAND test_multichannel_linear_resampler
    )

    add_executable(
        test_fifo_drift_controller
        tests/io/test_fifo_drift_controller.cpp
    )

    target_link_libraries(
        test_fifo_drift_controller
        PRIVATE
            grafite_core
    )

    add_test(
        NAME fifo_drift_controller
        COMMAND test_fifo_drift_controller
    )

    add_executable(
        test_fifo_drift_simulation
        tests/io/test_fifo_drift_simulation.cpp
    )

    target_link_libraries(
        test_fifo_drift_simulation
        PRIVATE
            grafite_core
    )

    add_test(
        NAME fifo_drift_simulation
        COMMAND test_fifo_drift_simulation
    )

    add_executable(
        test_fifo_drift_end_to_end
        tests/io/test_fifo_drift_end_to_end.cpp
    )

    target_link_libraries(
        test_fifo_drift_end_to_end
        PRIVATE
            grafite_core
    )

    add_test(
        NAME fifo_drift_end_to_end
        COMMAND test_fifo_drift_end_to_end
    )

    add_executable(
        test_channel_routing
        tests/io/test_channel_routing.cpp
    )

    target_link_libraries(
        test_channel_routing
        PRIVATE
            grafite_core
    )

    add_test(
        NAME channel_routing
        COMMAND test_channel_routing
    )

    add_executable(
        test_ring_buffer_playback_processor
        tests/io/test_ring_buffer_playback_processor.cpp
    )

    target_link_libraries(
        test_ring_buffer_playback_processor
        PRIVATE
            grafite_core
    )

    add_test(
        NAME ring_buffer_playback_processor
        COMMAND test_ring_buffer_playback_processor
    )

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

option(GRAFITE_BUILD_EXAMPLES "Build GRAFITE examples" ON)

if(GRAFITE_BUILD_EXAMPLES)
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

option(GRAFITE_BUILD_COREAUDIO "Build native CoreAudio components" ON)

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

option(GRAFITE_BUILD_COREMIDI "Build native CoreMIDI input" ON)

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

option(GRAFITE_BUILD_DAEMON "Build grafited headless host" ON)

if(GRAFITE_BUILD_DAEMON)
    find_package(Threads REQUIRED)
    add_executable(grafited
        apps/grafited/main.cpp
        apps/grafited/options.cpp
        apps/grafited/service.cpp
        apps/grafited/control.cpp
        apps/grafited/self_test.cpp
    )
    target_link_libraries(grafited PRIVATE grafite_core Threads::Threads)

    if(UNIX)
        target_compile_definitions(grafited PRIVATE GRAFITED_LOCAL_HTTP)
        # Embed only the three known assets; no runtime filesystem serving.
        set(grafited_web_dir "${CMAKE_CURRENT_SOURCE_DIR}/apps/grafited/web")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
            "${grafited_web_dir}/index.html"
            "${grafited_web_dir}/synth.css"
            "${grafited_web_dir}/synth.js")
        file(READ "${grafited_web_dir}/index.html" GRAFITED_WEB_HTML)
        file(READ "${grafited_web_dir}/synth.css" GRAFITED_WEB_CSS)
        file(READ "${grafited_web_dir}/synth.js" GRAFITED_WEB_JS)
        configure_file("${grafited_web_dir}/web_assets.hpp.in"
            "${CMAKE_CURRENT_BINARY_DIR}/generated/web_assets.hpp" @ONLY)
        target_include_directories(grafited PRIVATE
            "${CMAKE_CURRENT_BINARY_DIR}/generated")
    endif()

    if(APPLE AND GRAFITE_BUILD_COREAUDIO)
        target_compile_definitions(grafited PRIVATE GRAFITED_COREAUDIO)
        target_link_libraries(grafited PRIVATE
            "-framework AudioToolbox" "-framework CoreAudio")
        if(TARGET grafite_coremidi)
            target_compile_definitions(grafited PRIVATE GRAFITED_COREMIDI)
            target_link_libraries(grafited PRIVATE grafite_coremidi)
        endif()
    endif()

    if(TARGET grafite_alsa)
        target_compile_definitions(grafited PRIVATE GRAFITED_ALSA)
        target_link_libraries(grafited PRIVATE grafite_alsa)
    endif()

    if(GRAFITE_BUILD_TESTS)
        if(UNIX)
            find_package(Python3 QUIET COMPONENTS Interpreter)
            if(Python3_Interpreter_FOUND)
                add_test(NAME grafited_local_http
                    COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/runtime/grafited_http.py
                    $<TARGET_FILE:grafited>)
                set_tests_properties(grafited_local_http PROPERTIES TIMEOUT 30)
            endif()
        endif()
        # Optional development-only JS test runner; no runtime dependency.
        find_program(GRAFITE_NODE_EXECUTABLE NAMES node nodejs)
        if(GRAFITE_NODE_EXECUTABLE)
            add_test(NAME grafited_web_controller
                COMMAND ${GRAFITE_NODE_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/runtime/grafited_web.cjs)
            set_tests_properties(grafited_web_controller PROPERTIES TIMEOUT 20)
        endif()
        add_test(NAME grafited_self_test COMMAND grafited --self-test)
        add_test(NAME grafited_multigraph_self_test COMMAND grafited
            --self-test-multigraph)
        add_test(NAME grafited_null_smoke COMMAND grafited
            --backend=null --seconds=1 --demo --state)
        add_test(NAME grafited_output_protection_off COMMAND grafited
            --backend=null --seconds=1 --demo --output-protection=off)
        set_tests_properties(grafited_output_protection_off PROPERTIES TIMEOUT 20)
        add_test(NAME grafited_reject_conflicting_producers COMMAND grafited
            --backend=null --demo --midi=0)
        set_tests_properties(grafited_reject_conflicting_producers
            PROPERTIES WILL_FAIL TRUE)
        set_tests_properties(grafited_self_test grafited_multigraph_self_test
            grafited_null_smoke
            grafited_reject_conflicting_producers PROPERTIES TIMEOUT 20)
    endif()
endif()

# Apply internal diagnostics to concrete targets, not the public interface.
if(_grafite_warning_flags OR _grafite_sanitizer_flags)
    grafite_apply_diagnostics()
endif()
