# vcc's own build: the toolchain in src/, with CMake and Ninja.  The tools go
# to VCC_OUT (build/linux/src on Linux, build/src on macOS, a -asan/-tsan
# suffix for the sanitizer variants), where the harnesses find them; the
# build tree holds CMake's files and the objects.  Every choice is a cache
# option set at configure time; nothing is read from the environment.
#
#   src/scripts/cmake [-j N] TARGET...     # what scripts and CI run (tree: OUT's sibling cmake/NAME)
#   cmake --preset vcc && cmake --build --preset vcc     # by hand, from src/ (tree: build/cmake/PRESET)
#
# Targets: vcc (every tool, the default), vbuild, vccrt,
# builtin-registrations, clang-builtin-reader-check, compile-commands,
# vcc-cxx-check, fuzz, fuzz-regress, fuzz-diff.
cmake_minimum_required(VERSION 3.28) # (3.28: C++ modules)
if(CMAKE_HOST_WIN32)
  include(msvc-environment.cmake) # cl's developer environment, so no developer prompt is needed
  project(vcc LANGUAGES C CXX)
else()
  # the compilers the presets used to name: clang unless CC, CXX or -DCMAKE_*_COMPILER say otherwise
  foreach(lang C ASM)
    if(NOT DEFINED CMAKE_${lang}_COMPILER AND NOT DEFINED ENV{${lang}})
      set(CMAKE_${lang}_COMPILER clang)
    endif()
  endforeach()
  if(NOT DEFINED CMAKE_CXX_COMPILER AND NOT DEFINED ENV{CXX})
    set(CMAKE_CXX_COMPILER clang++)
  endif()
  # v++ scans for C++ modules itself (built by v++: self-hosting)
  if("${CMAKE_CXX_COMPILER}" MATCHES "/v\\+\\+$")
    set(vcc_self_hosted ON)
    set(CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS "${CMAKE_CXX_COMPILER}" CACHE FILEPATH "The module scanner")
  endif()
  include(cmake/module-scanner.cmake) # clang's own clang-scan-deps
  project(vcc LANGUAGES C CXX ASM)
  # vcc links with the C driver and no C++ library, as the Makefile does
  set(CMAKE_CXX_IMPLICIT_LINK_LIBRARIES "")
  set(CMAKE_CXX_IMPLICIT_LINK_DIRECTORIES "")
endif()

# CMake 4.5 gives every target that scans for modules the C++ library's, built with the target's own flags; none here
# imports it.  (Empty: there is none.)
set(CMAKE_CXX_STDLIB_MODULES_JSON "")

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  set(vcc_clang ON)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR MSVC)
  set(vcc_clang OFF)
else()
  message(FATAL_ERROR "vcc builds with clang, g++ or cl; got ${CMAKE_CXX_COMPILER_ID}")
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 15)
  message(FATAL_ERROR "vcc needs GCC 15 or later (an earlier one miscompiles C++ modules); got ${CMAKE_CXX_COMPILER_VERSION}")
endif()

# ---- options ----
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
  set(vcc_default_out "${CMAKE_CURRENT_SOURCE_DIR}/../build/src")
elseif(CMAKE_HOST_WIN32)
  set(vcc_default_out "${CMAKE_CURRENT_SOURCE_DIR}/../build/windows/src")
else()
  set(vcc_default_out "${CMAKE_CURRENT_SOURCE_DIR}/../build/linux/src")
endif()
set(VCC_SANITIZE "" CACHE STRING "Sanitizer variant: empty, address (ASan+UBSan) or thread (TSan)")
set_property(CACHE VCC_SANITIZE PROPERTY STRINGS "" address thread)
set(vcc_out_suffix "")
if(VCC_SANITIZE STREQUAL "address")
  set(vcc_out_suffix "-asan")
elseif(VCC_SANITIZE STREQUAL "thread")
  set(vcc_out_suffix "-tsan")
elseif(NOT VCC_SANITIZE STREQUAL "")
  message(FATAL_ERROR "VCC_SANITIZE=${VCC_SANITIZE}: address, thread or empty")
endif()
set(VCC_OUT "${vcc_default_out}${vcc_out_suffix}" CACHE PATH "Where the tools go (the Makefile's OUT)")
option(VCC_WERROR "Warnings are errors" ON)
set(vcc_werror_flag "")
if(VCC_WERROR AND NOT CMAKE_HOST_WIN32)
  set(vcc_werror_flag -Werror)
endif()
option(VCC_EXTRA_WARNINGS "The warnings beyond -Wall -Wextra (the Makefile's VCC_WARN)" ON)
set(VCC_LTO "" CACHE STRING "LTO flag, e.g. -flto=thin (off: the split modules are one TU each)")
set(VCC_PGO "" CACHE STRING "PGO flag: -fprofile-instr-generate, or -fprofile-instr-use=/abs/merged.profdata")
set(VCC_HOST_CPU "" CACHE STRING "Host CPU flags (default: -mcpu=native or apple-m1 on arm64, -march=x86-64 -mtune=generic on x86-64)")
set(VCCRT_CC "" CACHE STRING "vccrt: the target compiler (runtime/build.sh's CC; default vcc's own v++)")
set(VCCRT_AR "" CACHE STRING "vccrt: the archiver (runtime/build.sh's AR; default vcc's own var)")
# The register allocator's result checked in every compile, as -fvir-check does.  On on GitHub's runners, whose tests
# are what finds a wrong one; -fvir-check and -fno-vir-check overrule it
set(vcc_check_allocation_default OFF)
if(DEFINED ENV{GITHUB_ACTIONS})
  set(vcc_check_allocation_default ON)
endif()
option(VCC_CHECK_ALLOCATION "v++ checks each register allocation unless told otherwise" ${vcc_check_allocation_default})
if(VCC_CHECK_ALLOCATION)
  set_source_files_properties(vroom/generator-options.cpp PROPERTIES COMPILE_DEFINITIONS VCC_CHECK_ALLOCATION=1)
endif()
# ccache, when installed, for every compile (rebuilds after a switch of branch or a clean
# are mostly hits); -DVCC_CCACHE=OFF compiles without it
option(VCC_CCACHE "Compile through ccache when it is installed" ON)
find_program(VCC_CCACHE_PROGRAM ccache)
if(VCC_CCACHE AND VCC_CCACHE_PROGRAM)
  set(CMAKE_C_COMPILER_LAUNCHER "${VCC_CCACHE_PROGRAM}")
  set(CMAKE_CXX_COMPILER_LAUNCHER "${VCC_CCACHE_PROGRAM}")
  set(CMAKE_ASM_COMPILER_LAUNCHER "${VCC_CCACHE_PROGRAM}")
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(SRC "${CMAKE_CURRENT_SOURCE_DIR}")
set(OUT "${VCC_OUT}")
set(GEN "${OUT}/generated/include")
file(MAKE_DIRECTORY "${OUT}" "${GEN}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${OUT}")
# the flags are all ours: no build type adds -O or -g
set(CMAKE_BUILD_TYPE "" CACHE STRING "" FORCE)

# ---- the build, in order: each file uses what the ones above it set ----
include(cmake/host.cmake)
include(cmake/flags.cmake)
include(cmake/functions.cmake)

# ---- source lists: sources.cmake (shared by every host) ----
include(sources.cmake)
set(LEX_ASM "")
# Fil-C (memory-safe clang, https://fil-c.org) takes no hand-written assembly:
# the scalar lexer instead of x86-simd.S
include(CheckCXXSourceCompiles)
check_cxx_source_compiles("#ifndef __FILC__\n#error\n#endif\nint main() {}" VCC_HOST_FILC)
# glibc (not musl): the image zone and its malloc (__data_start, __libc_malloc)
check_cxx_source_compiles("#include <stdio.h>\n#ifndef __GLIBC__\n#error\n#endif\nint main() {}" VCC_HOST_GLIBC)
option(VCC_LEX_SCALAR "The scalar lexer (what a host without the assembly uses: Fil-C, MSVC)" OFF)
if(VCC_HOST_FILC OR VCC_LEX_SCALAR OR MSVC)
  add_compile_definitions(VLEX_SCALAR=1)
elseif(host_arch STREQUAL "x86_64")
  set(LEX_ASM frontend/lex/x86-simd.S)
endif()
include(cmake/generated-builtins.cmake)
include(cmake/modules.cmake)
include(cmake/tools.cmake)
include(cmake/virprove.cmake)
include(cmake/runtime.cmake)

set(vcc_all ${libvcc_dep} ${vccrt_msvc_dep} compile-commands ${vtest_dep} v++ vrustc vlink vasm virtest viralloc task-test process-test ${seh_handler_test_dep} pp-cxx-token-test lex-tokens-release-test command-lines-test windows-arm64-image-test windows-unwind-tables-test sema-model-test vroom-library-test vroom-scheduler-test vroom-toolchain-test vroom-compile-test vroom-link-test vroom-archive-test clang-command-test rustc-command-test ${link_time_test_dep})
if(NOT MSVC)
  list(APPEND vcc_all lextest)
endif()
add_custom_target(vcc ALL DEPENDS ${vcc_all})

include(cmake/vbuild-vccrt.cmake)
include(cmake/install.cmake)

# ---- compile_commands.json for editors, at the Makefile's place ----
add_custom_target(compile-commands
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_BINARY_DIR}/compile_commands.json"
          "${OUT}/compile_commands.json"
  DEPENDS builtin-registrations VERBATIM)

include(cmake/syntax-checks.cmake)
include(cmake/fuzz.cmake)
include(cmake/test-list.cmake)
include(tests.cmake)
if(NOT MSVC) # (the CI jobs of Linux and macOS: sh wrappers)
  include(ci-tests.cmake)
endif()
