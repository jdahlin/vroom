# Unit tests of the code generator's internals (src/test/codegen-units): each is a host program that #includes one
# implementation file of src/ and asserts its contract; they replace the bench/vcc-*.py harnesses that compiled the
# same text with clang.  `ctest -L unit` builds them (the fixture below) and runs them; the sanitizer presets build
# them with the sanitizers.  A *mutation* test builds the program against a copy of the implementation with one
# line changed and must fail an assertion: the contract notices the change (only the multiply recipe has one: the
# exact-slot mutations of vcc-rec-slots.py named text that no longer exists).
set(UNIT_SOURCES "${SRC}/test/codegen-units")
set(UNIT_OUT "${OUT}/unit-tests")
set(unit_targets "")

function(codegen_unit name std)
  set(source "${UNIT_SOURCES}/${name}.cpp")
  add_executable(unit-${name} EXCLUDE_FROM_ALL ${source})
  target_include_directories(unit-${name} PRIVATE ${SRC} ${SRC}/include ${SRC}/include/host-posix
                             ${OUT}/generated/include)
  target_compile_options(unit-${name} PRIVATE -std=gnu++${std} -Wno-c++11-narrowing -O1 -g ${ARGN})
  set_target_properties(unit-${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${UNIT_OUT}")
  add_test(NAME unit-${name} COMMAND unit-${name})
  set_tests_properties(unit-${name} PROPERTIES LABELS "unit;fast;arm64;generic" FIXTURES_REQUIRED unit-tests TIMEOUT 60)
  set(unit_targets ${unit_targets} unit-${name} PARENT_SCOPE)
endfunction()

# A mutation of one implementation file: IMPLEMENTATION (relative to src/, the file the unit includes), the unit's
# source, the text replaced and its replacement (a regular expression, which must match once)
function(codegen_unit_mutant name unit implementation std from to)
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
  add_executable(unit-${name} EXCLUDE_FROM_ALL "${UNIT_OUT}/${name}.cpp")
  target_include_directories(unit-${name} PRIVATE ${SRC} ${SRC}/include ${SRC}/include/host-posix
                             ${OUT}/generated/include ${directory})
  target_compile_options(unit-${name} PRIVATE -std=gnu++${std} -Wno-c++11-narrowing -O1 -g)
  set_target_properties(unit-${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${UNIT_OUT}")
  add_test(NAME unit-${name} COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:unit-${name}> -P ${SRC}/unit-mutant.cmake)
  set_tests_properties(unit-${name} PROPERTIES LABELS "unit;fast;arm64;generic" FIXTURES_REQUIRED unit-tests TIMEOUT 60)
  set(unit_targets ${unit_targets} unit-${name} PARENT_SCOPE)
endfunction()

codegen_unit(switch-plan 23)
codegen_unit(udivconst 23 -Wno-undefined-internal)
codegen_unit(sdivconst 23 -Wno-undefined-internal)
codegen_unit(rec-copies 20)
codegen_unit(rec-dead 20)
codegen_unit(rec-effects 23)
codegen_unit(rec-mulconst 23)
codegen_unit(rec-slots 20)
codegen_unit(rec-slot-values 20)
codegen_unit(flow 20)
codegen_unit(flow-values 20)
codegen_unit(unused-init 23)
codegen_unit(emit-names-asm 20 -D_GNU_SOURCE -ffunction-sections -fdata-sections)
codegen_unit(x86native 23)
codegen_unit(emit-names-builtins 20 -D_GNU_SOURCE -ffunction-sections -fdata-sections)
target_link_options(unit-emit-names-asm PRIVATE -Wl,--gc-sections)
target_link_options(unit-emit-names-builtins PRIVATE -Wl,--gc-sections)
add_dependencies(unit-emit-names-asm builtin-registrations)
add_dependencies(unit-emit-names-builtins builtin-registrations)

set(implementation_include "codegen/opt/mulconst.cpp")
codegen_unit_mutant(rec-mulconst-mutant rec-mulconst codegen/opt/mulconst.cpp 23 "case[ \t\r\n]+3[ \t\r\n]*:[ \t\r\n]*return[ \t\r\n]+1[ \t\r\n]*;" "case 3: return 2;")

add_custom_target(unit-tests DEPENDS ${unit_targets})
add_test(NAME unit-tests-build COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target unit-tests)
set_tests_properties(unit-tests-build PROPERTIES FIXTURES_SETUP unit-tests LABELS "unit;arm64;generic" TIMEOUT 1800)
