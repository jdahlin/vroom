# Unit tests of the code generator's internals (src/test/codegen-units): each is a host program that #includes one
# implementation file of src/ and asserts its contract; they replace the src/scripts/vcc-*.py harnesses that compiled the
# same text with clang.  `vtest --tests -L unit` builds them (the fixture below) and runs them; the sanitizer presets build
# them with the sanitizers.  A *mutation* test builds the program against a copy of the implementation with one
# line changed and must fail an assertion: the contract notices the change (only the multiply recipe has one: the
# exact-slot mutations of vcc-rec-slots.py named text that no longer exists).
set(UNIT_SOURCES "${SRC}/test/codegen-units")
set(UNIT_OUT "${OUT}/unit-tests")
set(unit_targets "")

function(codegen_unit name std)
  if(MSVC) # these units rely on GNU C++: braces that narrow, --gc-sections dropping the helpers the unit never reaches, __int128
    return()
  endif()
  set(source "${UNIT_SOURCES}/${name}.cpp")
  add_executable(unit-${name} EXCLUDE_FROM_ALL ${source} ${SRC}/common/fail.cpp ${SRC}/port/failure.cpp)
  target_include_directories(unit-${name} PRIVATE ${SRC} ${SRC}/include ${SRC}/include/host-${host_layer}
                             ${OUT}/generated/include)
  if(MSVC)
    target_compile_options(unit-${name} PRIVATE ${cxx_dialect} ${vcc_fast})
    target_link_libraries(unit-${name} PRIVATE ${host_libs})
  else()
    target_compile_options(unit-${name} PRIVATE -std=gnu++${std} -Wno-c++11-narrowing -O1 -g -ffunction-sections -fdata-sections ${ARGN})
  endif()
  # the implementation file calls VPRIV helpers the unit does not define: they are
  # extern now, so drop the functions the unit never reaches instead of failing the link
  if(NOT MSVC)
    target_link_options(unit-${name} PRIVATE -Wl,--gc-sections)
  endif()
  set_target_properties(unit-${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${UNIT_OUT}")
  vcc_add_test(NAME unit-${name} COMMAND unit-${name})
  vcc_test_properties(unit-${name} PROPERTIES LABELS "unit;fast;arm64;generic" FIXTURES_REQUIRED unit-tests TIMEOUT 60)
  set(unit_targets ${unit_targets} unit-${name} PARENT_SCOPE)
endfunction()

# A mutation of one implementation file: IMPLEMENTATION (relative to src/, the file the unit includes), the unit's
# source, the text replaced and its replacement (a regular expression, which must match once)
function(codegen_unit_mutant name unit implementation std from to)
  if(MSVC) # (see codegen_unit)
    return()
  endif()
  file(READ "${SRC}/${implementation}" text)
  get_filename_component(directory "${SRC}/${implementation}" DIRECTORY)
  string(REPLACE "#include \"../codegen-internal.h\"" "#include \"${SRC}/codegen/codegen-internal.h\"" text "${text}")
  string(REGEX REPLACE "${from}" "${to}" mutated "${text}")
  if(mutated STREQUAL text)
    message(FATAL_ERROR "mutation ${name}: '${from}' is not in ${implementation}")
  endif()
  file(READ "${UNIT_SOURCES}/${unit}.cpp" program)
  string(REPLACE "#include \"${implementation_include}\"" "${mutated}" program "${program}")
  file(WRITE "${UNIT_OUT}/${name}.cpp" "${program}")
  add_executable(unit-${name} EXCLUDE_FROM_ALL "${UNIT_OUT}/${name}.cpp" ${SRC}/common/fail.cpp ${SRC}/port/failure.cpp)
  target_include_directories(unit-${name} PRIVATE ${SRC} ${SRC}/include ${SRC}/include/host-${host_layer}
                             ${OUT}/generated/include ${directory})
  if(MSVC)
    target_compile_options(unit-${name} PRIVATE ${cxx_dialect} ${vcc_fast})
    target_link_libraries(unit-${name} PRIVATE ${host_libs})
  else()
    target_compile_options(unit-${name} PRIVATE -std=gnu++${std} -Wno-c++11-narrowing -O1 -g -ffunction-sections -fdata-sections)
  endif()
  # the implementation file calls VPRIV helpers the unit does not define: they are
  # extern now, so drop the functions the unit never reaches instead of failing the link
  if(NOT MSVC)
    target_link_options(unit-${name} PRIVATE -Wl,--gc-sections)
  endif()
  set_target_properties(unit-${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${UNIT_OUT}")
  vcc_add_test(NAME unit-${name} COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:unit-${name}> -P ${SRC}/unit-mutant.cmake)
  vcc_test_properties(unit-${name} PROPERTIES LABELS "unit;fast;arm64;generic" FIXTURES_REQUIRED unit-tests TIMEOUT 60)
  set(unit_targets ${unit_targets} unit-${name} PARENT_SCOPE)
endfunction()

codegen_unit(switch-plan 23)
codegen_unit(rec-copies 23)
codegen_unit(rec-dead 23)
codegen_unit(rec-effects 23)
codegen_unit(rec-mulconst 23)
codegen_unit(rec-slots 23)
codegen_unit(rec-slot-values 23)
codegen_unit(flow 23)
codegen_unit(flow-values 23)
codegen_unit(unused-init 23)
codegen_unit(emit-names-asm 23 -D_GNU_SOURCE -ffunction-sections -fdata-sections)
codegen_unit(x86native 23)
codegen_unit(perf-lifecycle 23 -pthread)
codegen_unit(emit-names-builtins 23 -D_GNU_SOURCE -ffunction-sections -fdata-sections)
if(NOT MSVC)
  target_link_options(unit-emit-names-asm PRIVATE -Wl,--gc-sections)
  target_link_options(unit-emit-names-builtins PRIVATE -Wl,--gc-sections)
  add_dependencies(unit-emit-names-asm builtin-registrations)
  add_dependencies(unit-emit-names-builtins builtin-registrations)
endif()

set(implementation_include "codegen/opt/mulconst.cpp")
codegen_unit_mutant(rec-mulconst-mutant rec-mulconst codegen/opt/mulconst.cpp 23 "case[ \t\r\n]+3[ \t\r\n]*:[ \t\r\n]*return[ \t\r\n]+1[ \t\r\n]*;" "case 3: return 2;")

# The unit tests of src/common and src/port (src/test/common/*-test.c, C++ in a .c file): each includes the headers it
# tests and returns the number of failed CHECKs; linked with common/fail.cpp, port/failure.cpp, archive-reader.cpp, constant-arithmetic.cpp, digest-md5.cpp, itanium-demangle.cpp, regular-expression.cpp and
# port/reserve.cpp, under ASan and UBSan unless the test says "common-test: no-sanitize" (port/reserve.h maps where the
# sanitizers' shadow memory is), and once more under TSan when it says "common-test: threads".  They replace src/scripts/common-test.py.
set(unit_port_files "")
if(CMAKE_HOST_WIN32)
  set(unit_port_files ${SRC}/port/windows/directory.cpp) # (the directory calls file-test reaches)
endif()
file(GLOB common_tests CONFIGURE_DEPENDS "${SRC}/test/common/*-test.c")
foreach(source ${common_tests})
  get_filename_component(stem ${source} NAME_WE)
  file(READ ${source} text)
  set(sanitize -fsanitize=address,undefined -fno-sanitize-recover=undefined)
  if(text MATCHES "common-test: no-sanitize" OR MSVC)
    set(sanitize "")
  endif()
  set_source_files_properties(${source} PROPERTIES LANGUAGE CXX)
  add_executable(unit-common-${stem} EXCLUDE_FROM_ALL ${source} ${SRC}/common/fail.cpp ${SRC}/port/failure.cpp ${SRC}/common/archive-reader.cpp ${SRC}/common/constant-arithmetic.cpp ${SRC}/common/digest-md5.cpp
                 ${SRC}/common/itanium-demangle.cpp ${SRC}/common/regular-expression.cpp ${SRC}/port/reserve.cpp ${unit_port_files})
  target_include_directories(unit-common-${stem} PRIVATE ${SRC}/include ${SRC}/include/host-${host_layer} ${SRC}/test/common)
  if(MSVC)
    target_compile_options(unit-common-${stem} PRIVATE ${cxx_dialect} ${vcc_fast})
    target_link_options(unit-common-${stem} PRIVATE ${vcc_ldflags})
    target_link_libraries(unit-common-${stem} PRIVATE ${host_libs})
  else()
    target_compile_options(unit-common-${stem} PRIVATE -std=gnu++23 -fno-exceptions -O1 -g -Wall -Wextra -Werror -pthread
      -Wno-missing-field-initializers -Wno-missing-designated-field-initializers -Wno-c99-designator
      -Wno-deprecated-volatile ${sanitize})
    target_link_options(unit-common-${stem} PRIVATE -pthread ${sanitize})
  endif()
  set_target_properties(unit-common-${stem} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${UNIT_OUT}")
  vcc_add_test(NAME unit-common-${stem} COMMAND unit-common-${stem})
  vcc_test_properties(unit-common-${stem} PROPERTIES LABELS "unit;fast;arm64;generic;x86" FIXTURES_REQUIRED unit-tests TIMEOUT 120
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0;UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1")
  set(unit_targets ${unit_targets} unit-common-${stem})
  # one with threads runs under TSan too ("common-test: threads")
  if(text MATCHES "common-test: threads" AND NOT MSVC AND NOT VCC_SANITIZE)
    add_executable(unit-common-${stem}-tsan EXCLUDE_FROM_ALL ${source} ${SRC}/common/fail.cpp ${SRC}/port/failure.cpp ${SRC}/common/archive-reader.cpp ${SRC}/common/constant-arithmetic.cpp ${SRC}/common/digest-md5.cpp
                   ${SRC}/common/itanium-demangle.cpp ${SRC}/common/regular-expression.cpp ${SRC}/port/reserve.cpp ${unit_port_files})
    target_include_directories(unit-common-${stem}-tsan PRIVATE ${SRC}/include ${SRC}/include/host-${host_layer} ${SRC}/test/common)
    target_compile_options(unit-common-${stem}-tsan PRIVATE -std=gnu++23 -fno-exceptions -O1 -g -pthread
      -Wno-missing-field-initializers -Wno-missing-designated-field-initializers -Wno-c99-designator
      -Wno-deprecated-volatile -fsanitize=thread)
    target_link_options(unit-common-${stem}-tsan PRIVATE -pthread -fsanitize=thread)
    set_target_properties(unit-common-${stem}-tsan PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${UNIT_OUT}")
    vcc_add_test(NAME unit-common-${stem}-tsan COMMAND unit-common-${stem}-tsan)
    vcc_test_properties(unit-common-${stem}-tsan PROPERTIES LABELS "unit;fast;arm64;generic;x86" FIXTURES_REQUIRED unit-tests TIMEOUT 120)
    set(unit_targets ${unit_targets} unit-common-${stem}-tsan)
  endif()
endforeach()

# port/thread.h with no C++ library (src/test/port/thread-test.cpp): header-only, built with the library off
add_executable(unit-thread-test EXCLUDE_FROM_ALL ${SRC}/test/port/thread-test.cpp ${SRC}/common/fail.cpp ${SRC}/port/failure.cpp ${unit_port_files})
target_include_directories(unit-thread-test PRIVATE ${SRC}/include ${SRC}/include/host-${host_layer})
if(MSVC)
  target_compile_options(unit-thread-test PRIVATE ${cxx_dialect} ${vcc_fast})
  target_link_options(unit-thread-test PRIVATE ${vcc_ldflags})
  target_link_libraries(unit-thread-test PRIVATE ${host_libs})
else()
  target_compile_options(unit-thread-test PRIVATE -std=gnu++23 -fno-exceptions -fno-rtti -O1 -g -pthread)
  target_link_options(unit-thread-test PRIVATE -pthread)
endif()
set_target_properties(unit-thread-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${UNIT_OUT}")
vcc_add_test(NAME unit-thread-test COMMAND unit-thread-test)
vcc_test_properties(unit-thread-test PROPERTIES LABELS "unit;fast;arm64;generic;x86" FIXTURES_REQUIRED unit-tests TIMEOUT 60)
set(unit_targets ${unit_targets} unit-thread-test)

# port/stable-memory.h, a StableArray's address space
add_executable(unit-stable-memory-test EXCLUDE_FROM_ALL ${SRC}/test/port/stable-memory-test.cpp ${SRC}/common/fail.cpp ${SRC}/port/failure.cpp ${SRC}/port/reserve.cpp
               ${SRC}/port/page-snapshot.cpp ${SRC}/port/job-regions.cpp ${unit_port_files})
target_include_directories(unit-stable-memory-test PRIVATE ${SRC}/include ${SRC}/include/host-${host_layer})
if(MSVC)
  target_compile_options(unit-stable-memory-test PRIVATE ${cxx_dialect} ${vcc_fast})
  target_link_options(unit-stable-memory-test PRIVATE ${vcc_ldflags})
  target_link_libraries(unit-stable-memory-test PRIVATE ${host_libs})
else()
  target_compile_options(unit-stable-memory-test PRIVATE -std=gnu++23 -fno-exceptions -fno-rtti -O1 -g -pthread)
  target_link_options(unit-stable-memory-test PRIVATE -pthread)
endif()
set_target_properties(unit-stable-memory-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${UNIT_OUT}")
vcc_add_test(NAME unit-stable-memory-test COMMAND unit-stable-memory-test)
vcc_test_properties(unit-stable-memory-test PROPERTIES LABELS "unit;fast;arm64;generic;x86" FIXTURES_REQUIRED unit-tests TIMEOUT 60)
set(unit_targets ${unit_targets} unit-stable-memory-test)

add_custom_target(unit-tests DEPENDS ${unit_targets})
vcc_add_test(NAME unit-tests-build COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target unit-tests)
vcc_test_properties(unit-tests-build PROPERTIES FIXTURES_SETUP unit-tests LABELS "unit;arm64;generic" TIMEOUT 1800)
