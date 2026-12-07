execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env
        "RTSAN_OPTIONS=halt_on_error=1:abort_on_error=0:color=never"
        "${TEST_EXECUTABLE}" --violate
    RESULT_VARIABLE result ERROR_VARIABLE diagnostic TIMEOUT 15)
if(NOT result MATCHES "^[1-9][0-9]*$" OR
   NOT diagnostic MATCHES "RealtimeSanitizer" OR
   NOT diagnostic MATCHES "malloc")
    message(FATAL_ERROR "Expected RTSan malloc report; exit=${result}: ${diagnostic}")
endif()
