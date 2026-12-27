# cmake -P script of a mutation test: the program must fail an assertion (exit status not 0, `Assertion` on its
# standard error), which shows that the contract notices the change (unit-tests.cmake)
execute_process(COMMAND ${PROGRAM} RESULT_VARIABLE status ERROR_VARIABLE diagnostics OUTPUT_QUIET)
if(status EQUAL 0)
  message(FATAL_ERROR "the mutation survived: ${PROGRAM} exited 0")
endif()
if(NOT diagnostics MATCHES "Assertion")
  message(FATAL_ERROR "${PROGRAM} failed (${status}) without an assertion:\n${diagnostics}")
endif()
