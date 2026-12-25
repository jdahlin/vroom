# virprove: the VIR passes checked by Alive2 and Z3 (doc/PLAN-vir-alive2.md).  Off unless VCC_ALIVE2 names a checkout
# of https://github.com/AliveToolkit/alive2, at the commit below: its C++ interface changes without notice.  Only the
# part that needs no LLVM is built.  Needs libz3-dev.
set(VCC_ALIVE2 "" CACHE PATH "An Alive2 checkout: builds virprove")
set(alive2_commit 6f298a474626ff2cb92782bf28aff257a49cd1d9)
if(NOT VCC_ALIVE2)
  return()
endif()
execute_process(COMMAND git -C "${VCC_ALIVE2}" rev-parse HEAD
  OUTPUT_VARIABLE alive2_head OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
if(NOT alive2_head STREQUAL alive2_commit)
  message(FATAL_ERROR "virprove's proofs rest on Alive2 ${alive2_commit}, ${VCC_ALIVE2} is at ${alive2_head}")
endif()
find_library(Z3_LIBRARY z3 REQUIRED)
file(GLOB alive2_files "${VCC_ALIVE2}/ir/*.cpp" "${VCC_ALIVE2}/smt/*.cpp")
foreach(f compiler config crc errors file random sort stopwatch symexec unionfind version)
  list(APPEND alive2_files "${VCC_ALIVE2}/util/${f}.cpp")
endforeach()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/alive2/version_gen.h" "#define ALIVE_VERSION_MACRO \"${alive2_head}\"\n")
add_library(alive2 STATIC EXCLUDE_FROM_ALL ${alive2_files} "${VCC_ALIVE2}/tools/transform.cpp")
target_include_directories(alive2 PRIVATE "${VCC_ALIVE2}" "${CMAKE_CURRENT_BINARY_DIR}/alive2")
target_compile_options(alive2 PRIVATE -std=c++20 -O2 -w)
# (Alive2 throws and uses the C++ library, so virprove does too: none of the tools' flags)
add_executable(virprove EXCLUDE_FROM_ALL bin/virprove/virprove.cpp bin/virprove/translate.cpp
  $<TARGET_OBJECTS:lib> $<TARGET_OBJECTS:mod_vir>)
target_include_directories(virprove PRIVATE ${vcc_includes})
target_include_directories(virprove SYSTEM PRIVATE "${VCC_ALIVE2}")
target_compile_options(virprove PRIVATE -std=gnu++20 -include "${SRC}/bin/virprove/cxx20.h" -O2 -Wall -Wextra
  -Wno-missing-field-initializers -Wno-missing-designated-field-initializers)
target_link_libraries(virprove PRIVATE alive2 ${Z3_LIBRARY} -pthread)
set_target_properties(virprove PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${OUT}")
