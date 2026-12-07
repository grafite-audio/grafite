# Internal diagnostics. Never propagate these flags through grafite_core.
include(CheckCXXSourceCompiles)
include(CMakePushCheckState)

option(GRAFITE_ENABLE_WARNINGS "Enable project compiler warnings" OFF)
option(GRAFITE_WARNINGS_AS_ERRORS "Treat project warnings as errors" OFF)
option(GRAFITE_ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(GRAFITE_ENABLE_UBSAN "Enable UndefinedBehaviorSanitizer" OFF)
option(GRAFITE_ENABLE_TSAN "Enable ThreadSanitizer" OFF)
option(GRAFITE_ENABLE_RTSAN "Enable RealtimeSanitizer" OFF)

if(GRAFITE_WARNINGS_AS_ERRORS AND NOT GRAFITE_ENABLE_WARNINGS)
    message(FATAL_ERROR "GRAFITE_WARNINGS_AS_ERRORS requires GRAFITE_ENABLE_WARNINGS")
endif()
if((GRAFITE_ENABLE_TSAN AND (GRAFITE_ENABLE_ASAN OR GRAFITE_ENABLE_UBSAN
    OR GRAFITE_ENABLE_RTSAN)) OR (GRAFITE_ENABLE_RTSAN AND
    (GRAFITE_ENABLE_ASAN OR GRAFITE_ENABLE_UBSAN)))
    message(FATAL_ERROR "Use separate TSan and RTSan configurations")
endif()

set(_grafite_warning_flags "")
set(_grafite_sanitizer_flags "")
set(_grafite_sanitizer_compile_flags "")
set(_grafite_sanitizer_link_flags "")

if(GRAFITE_ENABLE_WARNINGS)
    if(MSVC)
        list(APPEND _grafite_warning_flags /W4)
        if(GRAFITE_WARNINGS_AS_ERRORS)
            list(APPEND _grafite_warning_flags /WX)
        endif()
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
        list(APPEND _grafite_warning_flags -Wall -Wextra -Wpedantic)
        if(GRAFITE_WARNINGS_AS_ERRORS)
            list(APPEND _grafite_warning_flags -Werror)
        endif()
    else()
        message(FATAL_ERROR "No GRAFITE warning policy for this compiler")
    endif()
endif()

if(GRAFITE_ENABLE_ASAN)
    list(APPEND _grafite_sanitizer_flags address)
endif()
if(GRAFITE_ENABLE_UBSAN)
    list(APPEND _grafite_sanitizer_flags undefined)
endif()
if(GRAFITE_ENABLE_TSAN)
    list(APPEND _grafite_sanitizer_flags thread)
endif()
if(GRAFITE_ENABLE_RTSAN)
    list(APPEND _grafite_sanitizer_flags realtime)
endif()

if(_grafite_sanitizer_flags)
    if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
        message(FATAL_ERROR "GRAFITE sanitizer configuration requires GCC or Clang")
    endif()
    list(JOIN _grafite_sanitizer_flags "," _grafite_sanitizers)
    set(_grafite_flag "-fsanitize=${_grafite_sanitizers}")
    list(APPEND _grafite_sanitizer_compile_flags
        "${_grafite_flag}" -fno-omit-frame-pointer)
    list(APPEND _grafite_sanitizer_link_flags "${_grafite_flag}")
    if(GRAFITE_ENABLE_UBSAN)
        list(APPEND _grafite_sanitizer_compile_flags
            -fno-sanitize-recover=undefined)
    endif()

    # Probe the compile AND link path; a recognized flag without the
    # compiler runtime is not usable. Cache by compiler and flag set.
    cmake_push_check_state(RESET)
    set(CMAKE_REQUIRED_FLAGS "${_grafite_flag}")
    set(CMAKE_REQUIRED_LINK_OPTIONS "${_grafite_flag}")
    if(GRAFITE_ENABLE_RTSAN)
        string(APPEND CMAKE_REQUIRED_FLAGS " -Werror=unknown-attributes")
        set(_grafite_probe [=[
            #ifndef __has_feature
            #error Clang feature detection is unavailable
            #endif
            #if !__has_feature(realtime_sanitizer)
            #error RealtimeSanitizer is not enabled
            #endif
            void process() [[clang::nonblocking]] {}
            int main() { process(); }
        ]=])
    else()
        set(_grafite_probe "int main() { return 0; }")
    endif()
    # Do not let a caller's cross-compilation STATIC_LIBRARY try-compile
    # setting turn this into a compile-only test.
    if(DEFINED CMAKE_TRY_COMPILE_TARGET_TYPE)
        set(_grafite_saved_try_compile "${CMAKE_TRY_COMPILE_TARGET_TYPE}")
    endif()
    set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
    string(MD5 _grafite_probe_key
        "${CMAKE_CXX_COMPILER}|${CMAKE_CXX_COMPILER_VERSION}|${_grafite_flag}")
    check_cxx_source_compiles("${_grafite_probe}"
        "GRAFITE_SANITIZER_SUPPORTED_${_grafite_probe_key}")
    if(DEFINED _grafite_saved_try_compile)
        set(CMAKE_TRY_COMPILE_TARGET_TYPE "${_grafite_saved_try_compile}")
    else()
        unset(CMAKE_TRY_COMPILE_TARGET_TYPE)
    endif()
    cmake_pop_check_state()
    if(NOT GRAFITE_SANITIZER_SUPPORTED_${_grafite_probe_key})
        message(FATAL_ERROR
            "Compiler/runtime does not support requested ${_grafite_flag}")
    endif()
    message(STATUS "GRAFITE diagnostic sanitizer: ${_grafite_sanitizers}")
endif()

# Call after all project targets have been declared in this directory.
# Static archives need instrumented objects, not a sanitizer link step.
function(grafite_apply_diagnostics)
    get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(_target IN LISTS _targets)
        get_target_property(_type "${_target}" TYPE)
        if(_type MATCHES "^(EXECUTABLE|STATIC_LIBRARY|SHARED_LIBRARY|MODULE_LIBRARY|OBJECT_LIBRARY)$")
            target_compile_options("${_target}" PRIVATE
                ${_grafite_warning_flags} ${_grafite_sanitizer_compile_flags})
            if(_type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)$")
                target_link_options("${_target}" PRIVATE
                    ${_grafite_sanitizer_link_flags})
            endif()
        endif()
    endforeach()
endfunction()
