# A successful negative test must fail normally, with the expected diagnostic.
# Do not use WILL_FAIL alone: an unrelated error must not count as success.
foreach(mode IN ITEMS check message near nan inf tolerance
        infinite-tolerance nan-tolerance)
    execute_process(
        COMMAND "${TEST_EXECUTABLE}" "--fail-${mode}"
        RESULT_VARIABLE result
        ERROR_VARIABLE diagnostic
        OUTPUT_VARIABLE output
        TIMEOUT 5
    )
    if(NOT "${result}" STREQUAL "1")
        message(FATAL_ERROR "${mode}: expected exit 1, got ${result}")
    endif()
    if(NOT diagnostic MATCHES "test_check[.]cpp:[0-9]+: GRAFITE_CHECK failed:")
        message(FATAL_ERROR "${mode}: missing diagnostic: ${diagnostic}")
    endif()
    if(mode STREQUAL "message" AND
       NOT diagnostic MATCHES "negative message probe")
        message(FATAL_ERROR "Missing contextual message: ${diagnostic}")
    endif()
    if(NOT mode STREQUAL "check" AND NOT mode STREQUAL "message" AND
       NOT diagnostic MATCHES "actual=.*expected=.*tolerance=")
        message(FATAL_ERROR "${mode}: missing numeric diagnostic")
    endif()
endforeach()
