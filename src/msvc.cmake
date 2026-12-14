# vcc built by MSVC (cl + link, doc/PLAN-msvc-host.md H5), included by
# CMakeLists.txt when the C++ compiler is cl.  The sources are the objects of
# v++'s Linux build (msvc-vxx-sources.txt); the generated builtin
# tables come from a Linux build (VCC_GENERATED_INCLUDE, default
# ../build/linux/src/generated/include) because their generator reads clang's
# .td files.  Each file compiles alone (no unity), -O1 by default.
set(VCC_GENERATED_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../build/linux/src/generated/include"
  CACHE PATH "The generated builtin tables (from a Linux build)")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/msvc-vxx-sources.txt" msvc_vpp_sources)
list(FILTER msvc_vpp_sources INCLUDE REGEX "\\.cpp$")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS msvc-vxx-sources.txt)

# the flags are all ours: no build type adds /RTC1, /Od or /EHsc
foreach(lang C CXX)
  set(CMAKE_${lang}_FLAGS "" CACHE STRING "" FORCE)
  foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_${lang}_FLAGS_${cfg} "" CACHE STRING "" FORCE)
  endforeach()
endforeach()

add_executable(v++ ${msvc_vpp_sources})
target_include_directories(v++ PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/include/host-windows"
  "${CMAKE_CURRENT_SOURCE_DIR}/include" "${VCC_GENERATED_INCLUDE}"
  "${CMAKE_CURRENT_SOURCE_DIR}")
set(MSVC_OPT "/O1" CACHE STRING "cl optimization flags")
target_compile_options(v++ PRIVATE /nologo /std:c++latest /permissive- /Zc:__cplusplus
  /Zc:preprocessor /utf-8 /EHs-c- /GR- /W1 /w14700 /w14701 /w14703 /FIhost/posix.h ${MSVC_OPT})
target_compile_definitions(v++ PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX
  _CRT_NONSTDC_NO_DEPRECATE WIN32_LEAN_AND_MEAN VLEX_SCALAR=1
  "VCC_INCDIR=\"${CMAKE_CURRENT_SOURCE_DIR}/headers\"")
target_link_options(v++ PRIVATE /STACK:67108864 /INCREMENTAL:NO)
target_link_libraries(v++ PRIVATE kernel32 user32 psapi ws2_32)

# the other tools: sources from the Linux build's targets, properties as v++'s
function(msvc_tool name)
  file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/msvc-${name}-sources.txt" sources)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS msvc-${name}-sources.txt)
  add_executable(${name} ${sources})
  foreach(prop INCLUDE_DIRECTORIES COMPILE_OPTIONS COMPILE_DEFINITIONS LINK_OPTIONS LINK_LIBRARIES)
    get_target_property(value v++ ${prop})
    set_target_properties(${name} PROPERTIES ${prop} "${value}")
  endforeach()
endfunction()
msvc_tool(virtest)
msvc_tool(vlink)
msvc_tool(vasm)
set_source_files_properties(ld/vlink-main.cpp PROPERTIES COMPILE_DEFINITIONS VLD_MAIN)

# The unit tests of src/common and src/port (src/test/common/*-test.c, C++ in a .c file; src/test/port/thread-test.cpp),
# as unit-tests.cmake builds them on Linux: each returns the number of failed CHECKs.  `cmake --build DIR --target
# unit-tests`; `ctest --preset vcc` builds them first (the unit-tests fixture) and runs them.
enable_testing()
set(msvc_unit_targets "")
set(msvc_unit_tests "")
file(GLOB msvc_unit_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/test/common/*-test.c")
list(APPEND msvc_unit_sources "${CMAKE_CURRENT_SOURCE_DIR}/test/port/thread-test.cpp")
foreach(source ${msvc_unit_sources})
  get_filename_component(stem ${source} NAME_WE)
  set_source_files_properties(${source} PROPERTIES LANGUAGE CXX)
  add_executable(unit-${stem} EXCLUDE_FROM_ALL ${source} common/fail.cpp common/constant-arithmetic.cpp
                 port/reserve.cpp port/windows/directory.cpp)
  foreach(prop INCLUDE_DIRECTORIES COMPILE_OPTIONS COMPILE_DEFINITIONS LINK_LIBRARIES)
    get_target_property(value vpp ${prop})
    set_target_properties(unit-${stem} PROPERTIES ${prop} "${value}")
  endforeach()
  target_include_directories(unit-${stem} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/test/common")
  add_test(NAME unit-${stem} COMMAND unit-${stem})
  set_tests_properties(unit-${stem} PROPERTIES LABELS "unit;fast" TIMEOUT 120)
  list(APPEND msvc_unit_targets unit-${stem})
  list(APPEND msvc_unit_tests unit-${stem})
endforeach()
add_custom_target(unit-tests DEPENDS ${msvc_unit_targets})
add_test(NAME unit-tests-build COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target unit-tests)
set_tests_properties(unit-tests-build PROPERTIES FIXTURES_SETUP unit-tests LABELS "unit" TIMEOUT 1800)
set_tests_properties(${msvc_unit_tests} PROPERTIES FIXTURES_REQUIRED unit-tests)
