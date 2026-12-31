# Run the probe in a fresh directory and check its verdict and cleanup.
file(REMOVE_RECURSE "${DIR}")
file(MAKE_DIRECTORY "${DIR}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "LAB_RENAME_PROBE_FAULT=${FAULT}"
    "${PROBE}" "${DIR}" RESULT_VARIABLE status OUTPUT_VARIABLE output)
message("${output}")
if(NOT status EQUAL "${STATUS}" OR NOT output MATCHES "summary usable=${USABLE}")
    message(FATAL_ERROR "unexpected probe result ${status}")
endif()
set(size_ok 1)
if(FAULT STREQUAL "size")
    set(size_ok 0)
endif()
if(NOT output MATCHES "step=moved_size ok=${size_ok} "
   OR NOT output MATCHES "step=source_missing ok=1 "
   OR NOT output MATCHES "step=moved_payload ok=1 ")
    message(FATAL_ERROR "unexpected moved-file evidence")
endif()
file(GLOB left RELATIVE "${DIR}" "${DIR}/*")
if(NOT left STREQUAL "rename-probe.log")
    message(FATAL_ERROR "probe left entries: ${left}")
endif()
