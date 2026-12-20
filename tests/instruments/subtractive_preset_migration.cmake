# Isolated build-directory workspace, never modify the fixture or user files.
string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef suffix)
set(work "${CMAKE_CURRENT_BINARY_DIR}/subtractive-migration-${suffix}")
file(MAKE_DIRECTORY "${work}")
set(source "${work}/legacy.json")
set(output "${work}/converted.json")
file(WRITE "${source}" [=[
{
  "format": "grafite.preset",
  "schema_version": 2,
  "id": "legacy",
  "parameters": [
    {"input":"filter","parameter":"cutoff","receiver":"filter:parameters",
     "type":"grafite.modulated_svf","contract_version":"1.0","unit":"Hz","value":800},
    {"input":"filter","parameter":"q","receiver":"filter:parameters",
     "type":"grafite.modulated_svf","contract_version":"1.0","unit":"ratio","value":1.25},
    {"input":"amp_env","parameter":"release","receiver":"amp_env:parameters",
     "type":"grafite.retrigger_adsr","contract_version":"1.0","unit":"s","value":0.3}
  ]
}
]=])
file(SHA256 "${source}" original)
execute_process(COMMAND "${MIGRATOR}" "${SESSION}" "${source}" "${output}"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(result STREQUAL "0" OR EXISTS "${output}")
    message(FATAL_ERROR "Missing explicit ladder settings must reject: ${out} ${err}")
endif()
execute_process(COMMAND "${MIGRATOR}" "${SESSION}" "${source}" "${output}" 50 1.5
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Migration failed: ${out} ${err}")
endif()
file(SHA256 "${output}" converted)
file(READ "${output}" text)
foreach(key IN ITEMS "grafite.oversampled_ladder" "grafite.switchable_adsr"
    "resonance" "drive" "release_mode")
    if(NOT text MATCHES "${key}")
        message(FATAL_ERROR "Missing migrated field ${key}")
    endif()
endforeach()
if(text MATCHES "\"parameter\": \"q\"")
    message(FATAL_ERROR "Legacy Q unexpectedly retained")
endif()
foreach(target IN ITEMS "${source}" "${output}")
    execute_process(COMMAND "${MIGRATOR}" "${SESSION}" "${source}" "${target}" 50 1.5
        RESULT_VARIABLE result)
    if(result STREQUAL "0")
        message(FATAL_ERROR "Existing file was overwritten")
    endif()
endforeach()
execute_process(COMMAND "${MIGRATOR}" "${SESSION}" "${output}" "${work}/checked.json"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Current preset validation failed: ${out} ${err}")
endif()
file(SHA256 "${source}" source_after)
file(SHA256 "${output}" output_after)
if(NOT original STREQUAL source_after OR NOT converted STREQUAL output_after)
    message(FATAL_ERROR "Source or existing output was modified")
endif()
file(REMOVE_RECURSE "${work}")
