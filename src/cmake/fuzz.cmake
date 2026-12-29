# The fuzz targets (test/fuzz/; AGENTS.md "Fuzzing").
if(NOT MSVC) # the fuzzers use clang's flags
# ---- fuzzing (test/fuzz/; AGENTS.md) ----
include(CheckCXXSourceCompiles)
set(CMAKE_REQUIRED_FLAGS -fsanitize=fuzzer)
set(CMAKE_REQUIRED_LINK_OPTIONS -fsanitize=fuzzer)
check_cxx_source_compiles(
  "#include <cstddef>\n#include <cstdint>\nextern \"C\" int LLVMFuzzerTestOneInput(const uint8_t *, size_t) { return 0; }"
  VCC_HAVE_LIBFUZZER)
unset(CMAKE_REQUIRED_FLAGS)
unset(CMAKE_REQUIRED_LINK_OPTIONS)
set(fuzz_flags -std=gnu11 -g -O1 ${host_cpu} ${host_defs} -pthread
  -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
  -Wall -Wno-unused-parameter)
set(fuzz_driver "")
set(fuzz_engine "")
if(VCC_HAVE_LIBFUZZER)
  set(fuzz_engine -fsanitize=fuzzer)
else()
  set(fuzz_driver test/fuzz/driver.c)
endif()
set_source_files_properties(test/fuzz/fuzz-lex.c test/fuzz/lexref.c test/fuzz/fuzz-pp.c
  test/fuzz/fuzz-diag.c test/fuzz/driver.c TARGET_DIRECTORY ${PROJECT_NAME} PROPERTIES LANGUAGE CXX)
function(vcc_fuzzer name)
  add_executable(${name} EXCLUDE_FROM_ALL ${ARGN} ${fuzz_driver} ${LEX_ASM} ${LEX_SRC} ${LIB_SRC})
  set_source_files_properties(test/fuzz/driver.c PROPERTIES LANGUAGE CXX)
  target_include_directories(${name} PRIVATE ${vcc_includes})
  # (-std=gnu11 first, as the Makefile: the later -std=gnu++23 wins)
  target_compile_options(${name} PRIVATE ${fuzz_flags} ${fuzz_engine}
    $<$<COMPILE_LANGUAGE:CXX>:${cxx_dialect}>)
  target_link_options(${name} PRIVATE -fsanitize=address,undefined ${fuzz_engine} -pthread)
  set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${OUT}/fuzz")
  add_dependencies(${name} builtin-registrations)
endfunction()
vcc_fuzzer(fuzz-lex test/fuzz/fuzz-lex.c test/fuzz/lexref.c)
vcc_fuzzer(fuzz-pp test/fuzz/fuzz-pp.c ${diag_SRC} ${pp_SRC} frontend/pp/dircache.cpp)
vcc_fuzzer(fuzz-diag test/fuzz/fuzz-diag.c ${diag_SRC} ${pp_SRC} frontend/pp/dircache.cpp)
foreach(fuzzer fuzz-pp fuzz-diag)
  vcc_cxx_module_files(${fuzzer} ${diag_interface_SRC} ${pp_interface_SRC})
endforeach()
set(fuzz_all fuzz-lex fuzz-pp fuzz-diag)
# the unwinder's sources are C and need nothing of ours
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  add_executable(fuzz-unwind EXCLUDE_FROM_ALL test/fuzz/fuzz-unwind.c runtime/linux/unwind-x86_64.S ${fuzz_driver})
  target_include_directories(fuzz-unwind PRIVATE ${vcc_includes})
  target_compile_options(fuzz-unwind PRIVATE $<$<NOT:$<COMPILE_LANGUAGE:ASM>>:${fuzz_flags} ${fuzz_engine}>
    $<$<COMPILE_LANGUAGE:CXX>:${cxx_dialect}>)
  target_link_options(fuzz-unwind PRIVATE -fsanitize=address,undefined ${fuzz_engine} -pthread)
  set_target_properties(fuzz-unwind PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${OUT}/fuzz")
  list(APPEND fuzz_all fuzz-unwind)
  set(fuzz_unwind_run COMMAND ${CMAKE_COMMAND} -E env ASAN_OPTIONS=detect_leaks=0
    "${OUT}/fuzz/fuzz-unwind" -runs=0 test/fuzz/regress/unwind)
endif()
add_custom_target(fuzz DEPENDS ${fuzz_all})
# compile_commands.json holds the compiles of vcc (as `make vcc` ran them), not
# the fuzz targets' or the offline reader's own, nor task-test's
# second port/task.cpp
set_target_properties(${fuzz_all} task_port task_fail
  PROPERTIES EXPORT_COMPILE_COMMANDS OFF)
if(NOT VCC_BUILTIN_READER_CXX)
  set_target_properties(clang-builtin-reader PROPERTIES EXPORT_COMPILE_COMMANDS OFF)
endif()
# (vcc exits with its arenas mapped: no LeakSanitizer, AGENTS.md "Sanitizers")
set(fuzz_run ${CMAKE_COMMAND} -E env ASAN_OPTIONS=detect_leaks=0)
add_custom_target(fuzz-regress
  COMMAND ${fuzz_run} "${OUT}/fuzz/fuzz-lex" -runs=0 test/fuzz/regress/lex
  COMMAND ${fuzz_run} "${OUT}/fuzz/fuzz-pp" -runs=0 -timeout=10 test/fuzz/regress/pp
  COMMAND ${fuzz_run} "${OUT}/fuzz/fuzz-diag" -runs=0 test/fuzz/regress/diag
  ${fuzz_unwind_run}
  DEPENDS fuzz WORKING_DIRECTORY "${SRC}" USES_TERMINAL)
add_custom_target(fuzz-diff
  COMMAND test/fuzz/pp-diff.py -j 4 test/fuzz/regress/pp test/fuzz/seeds/pp
  DEPENDS v++ WORKING_DIRECTORY "${SRC}" USES_TERMINAL)
endif()
