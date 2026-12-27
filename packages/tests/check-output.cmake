# cmake -DA=prog -DARGS="x;y" -DPATTERN=regex -DEXPECTED=text -P check-output.cmake
# Runs the program; it must exit 0, and the text PATTERN captures (one group) must be EXPECTED.
execute_process(COMMAND ${A} ${ARGS} RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "${A} exited ${rc}: ${out}${err}")
endif()
if(NOT "${out}${err}" MATCHES "${PATTERN}")
  message(FATAL_ERROR "${A}: no match for ${PATTERN} in ${out}${err}")
endif()
message(STATUS "${A}: ${CMAKE_MATCH_1}")
if(NOT CMAKE_MATCH_1 STREQUAL EXPECTED)
  message(FATAL_ERROR "expected ${EXPECTED}, got ${CMAKE_MATCH_1}")
endif()
