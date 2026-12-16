# vcc's own build: the toolchain in src/, with CMake and Ninja.  The tools go
# to VCC_OUT (build/linux/src on Linux, build/src on macOS, a -asan/-tsan
# suffix for the sanitizer variants), where the harnesses find them; the
# build tree holds CMake's files and the objects.  Every choice is a cache
# option set at configure time; nothing is read from the environment.
#
#   bench/cmake [-j N] TARGET...     # what scripts and CI run (tree: OUT's sibling cmake/NAME)
#   cmake --preset vcc && cmake --build --preset vcc     # by hand, from src/ (tree: build/cmake/PRESET)
#
# Targets: vcc (every tool, the default), vbuild, vccrt,
# builtin-registrations, clang-builtin-reader-check, compile-commands,
# cplusplus-check, vcc-cxx-check, fuzz, fuzz-regress, fuzz-diff.
cmake_minimum_required(VERSION 3.25)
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
  project(vcc LANGUAGES C CXX ASM)
  # vcc links with the C driver and no C++ library, as the Makefile does
  set(CMAKE_CXX_IMPLICIT_LINK_LIBRARIES "")
  set(CMAKE_CXX_IMPLICIT_LINK_DIRECTORIES "")
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  set(vcc_clang ON)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR MSVC)
  set(vcc_clang OFF)
else()
  message(FATAL_ERROR "vcc builds with clang, g++ or cl; got ${CMAKE_CXX_COMPILER_ID}")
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

# ---- host ----
set(host_arch "${CMAKE_HOST_SYSTEM_PROCESSOR}")
if(host_arch STREQUAL "arm64")
  set(host_arch aarch64)
elseif(host_arch STREQUAL "AMD64")
  set(host_arch x86_64)
endif()
if(CMAKE_HOST_WIN32)
  set(host_defs "")
  set(host_libs kernel32 user32 psapi ws2_32)
  set(host_cpu_default "")
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
  set(host_defs -D_DARWIN_C_SOURCE)
  set(host_libs "")
  set(host_cpu_default -mcpu=apple-m1)
  set(llvm_root /opt/homebrew/opt/llvm)
else()
  if(vcc_clang)
    execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-resource-dir
      OUTPUT_VARIABLE resource_dir OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(resource_inc "${resource_dir}/include")
  else()
    # gcc has no resource directory, and its intrinsic headers use extensions
    # vcc does not parse: the headers vcc compiles against are clang's, when
    # clang is installed (build time only); else gcc's private include directory
    find_program(vcc_resource_clang NAMES clang clang-23 clang-22 clang-21 clang-20)
    set(resource_dir "")
    if(vcc_resource_clang)
      execute_process(COMMAND "${vcc_resource_clang}" -print-resource-dir
        OUTPUT_VARIABLE resource_dir OUTPUT_STRIP_TRAILING_WHITESPACE)
      set(resource_inc "${resource_dir}/include")
    endif()
    if(NOT resource_dir)
      execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-file-name=include
        OUTPUT_VARIABLE resource_inc OUTPUT_STRIP_TRAILING_WHITESPACE)
      set(resource_dir "${resource_inc}")
    endif()
  endif()
  if(NOT resource_dir)
    message(FATAL_ERROR "${CMAKE_C_COMPILER} printed no resource directory: vcc needs the compiler's headers (stddef.h)")
  endif()
  get_filename_component(compiler_real "${CMAKE_C_COMPILER}" REALPATH)
  get_filename_component(llvm_bin "${compiler_real}" DIRECTORY)
  get_filename_component(llvm_root "${llvm_bin}" DIRECTORY)
  set(host_defs -D_GNU_SOURCE "-DVCC_RESDIR=\"${resource_inc}\""
    "-DVROOM_LLVM_BIN=\"${llvm_root}/bin\"")
  set(host_libs m)
  if(host_arch STREQUAL "x86_64")
    # CRC32C and AVX lexer paths dispatch at run time
    set(host_cpu_default -march=x86-64 -mtune=generic)
  else()
    # Apple cores (implementer 0x61: a VM on a Mac, Asahi) report no CPU part,
    # so -mcpu=native falls back to generic; name the core instead
    file(STRINGS /proc/cpuinfo apple_core REGEX "implementer.*0x61" LIMIT_COUNT 1)
    if(apple_core)
      set(host_cpu_default -mcpu=apple-m1)
    else()
      set(host_cpu_default -mcpu=native)
    endif()
  endif()
endif()
if(VCC_HOST_CPU)
  separate_arguments(host_cpu UNIX_COMMAND "${VCC_HOST_CPU}")
else()
  set(host_cpu ${host_cpu_default})
endif()

# ---- flags (the Makefile's VCC_CFLAGS, VCC_FAST, VCC_LDFLAGS) ----
if(MSVC)
  # cl: the flags are all ours (no build type adds /RTC1, /Od or /EHsc); no sanitizers, LTO or PGO yet
  foreach(lang C CXX)
    set(CMAKE_${lang}_FLAGS "" CACHE STRING "" FORCE)
    foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
      set(CMAKE_${lang}_FLAGS_${cfg} "" CACHE STRING "" FORCE)
    endforeach()
  endforeach()
  if(VCC_SANITIZE OR VCC_LTO OR VCC_PGO)
    message(FATAL_ERROR "VCC_SANITIZE, VCC_LTO and VCC_PGO are not supported with cl")
  endif()
  # C4068: the sources' GCC and clang pragmas, which cl does not know
  set(MSVC_OPT "/O1" CACHE STRING "cl optimization flags")
  set(cxx_dialect /std:c++latest /permissive- /Zc:__cplusplus /Zc:preprocessor /utf-8 /EHs-c- /GR-)
  set(vcc_cflags /nologo /Z7 /W1 /wd4068 /w14700 /w14701 /w14703 /FIhost/posix.h -D_CRT_SECURE_NO_WARNINGS -DNOMINMAX
    -D_CRT_NONSTDC_NO_DEPRECATE -DWIN32_LEAN_AND_MEAN "-DVCC_INCDIR=\"${SRC}/headers\"")
  set(san_flags "")
  set(san_ld "")
  set(lto "")
  set(pgo "")
  set(pthread_flag "")
  if(VCC_WERROR)
    list(APPEND vcc_cflags /WX)
  endif()
  set(vcc_fast ${vcc_cflags} ${MSVC_OPT})
  set(vcc_ldflags /STACK:67108864 /INCREMENTAL:NO /DEBUG /OPT:REF /OPT:ICF) # (a .pdb beside every program: stacks, profilers, debuggers) # (64 MB: the parser's recursion)
  set(CPLUSPLUS_FLAGS "")
else()
set(pthread_flag -pthread)
set(cxx_dialect -std=gnu++23 -fno-exceptions)
# The sources are C that also compiles as C++; keep C++ from warning on its idioms
set(dialect_warn -Wno-missing-field-initializers -Wno-missing-braces)
if(vcc_clang)
  list(APPEND dialect_warn -Wno-c99-designator -Wno-vla-cxx-extension
    -Wno-writable-strings -Wno-deprecated-anon-enum-enum-conversion)
endif()
set(extra_warn -Wmissing-prototypes -Wunreachable-code -Wnull-dereference
  -Wredundant-decls -Wpointer-arith -Wextra-semi -Wcovered-switch-default
  -Wduplicate-enum -Wloop-analysis -Wunused-member-function -Wshadow-field -Wmissing-noreturn
  -Wundef -Wmissing-variable-declarations -Wformat=2 -Wno-format-nonliteral
  -Wconditional-uninitialized -Wcast-qual -Wunreachable-code-aggressive
  -Wunused-macros -Wextra-semi-stmt -Wformat-signedness
  -Wshadow-uncaptured-local -Wimplicit-int-conversion
  -Wshorten-64-to-32 -Wshadow -Wsign-conversion)
set(vcc_cflags -O2 -Wall -Wextra -Wimplicit-fallthrough -Wno-unused-parameter)
if(VCC_EXTRA_WARNINGS AND vcc_clang) # the extra warnings are clang's
  list(APPEND vcc_cflags ${extra_warn})
endif()
if(NOT vcc_clang)
  # GCC warnings that report what the sources do on purpose, or that clang has
  # no counterpart of and that are false positives here:
  #   format-truncation, stringop-truncation: bounded snprintf/strncpy into
  #     fixed buffers and Mach-O's 16-byte names truncate by design
  #   format-zero-length: an empty print() is a harmless call
  #   clobbered: GCC's guess about locals across setjmp; clang has no such check
  list(APPEND dialect_warn -Wno-format-truncation -Wno-stringop-truncation
    -Wno-format-zero-length -Wno-clobbered)
endif()
list(APPEND vcc_cflags ${dialect_warn})
if(APPLE)
  # Recent macOS SDKs mark sprintf(3) deprecated in favour of snprintf(3);
  # vcc's own callers already bound their buffers by hand, and glibc (Linux)
  # does not deprecate it, so this is SDK noise, not a vcc diagnostic.
  list(APPEND vcc_cflags -Wno-deprecated-declarations)
endif()
if(VCC_WERROR)
  list(APPEND vcc_cflags -Werror)
endif()
list(APPEND vcc_cflags ${host_defs} "-DVCC_INCDIR=\"${SRC}/headers\"")
set(san_flags "")
set(san_ld "")
set(vcc_opt -O2 ${host_cpu})
if(VCC_SANITIZE)
  set(vcc_opt -O1 ${host_cpu})
  set(san_flags -O1 -g -fno-omit-frame-pointer -Wno-deprecated-declarations)
  if(VCC_SANITIZE STREQUAL "address")
    list(APPEND san_flags -fsanitize=address,undefined)
    # ASan's frames are 2-3x larger: a 64 MB main stack for the parser's recursion
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
      set(san_ld "-Wl,-stack_size,0x4000000")
    endif()
  else()
    list(APPEND san_flags -fsanitize=thread)
  endif()
  if(VCC_LTO)
    message(FATAL_ERROR "the sanitizer variants build without LTO")
  endif()
endif()
list(APPEND vcc_cflags ${san_flags})
separate_arguments(lto UNIX_COMMAND "${VCC_LTO}")
separate_arguments(pgo UNIX_COMMAND "${VCC_PGO}")
set(vcc_fast ${vcc_cflags} ${vcc_opt} ${pgo} -pthread)
# -O3 also at link time: the driver passes it to ld, which then folds code
set(vcc_ldflags -O3 ${san_flags} ${san_ld} ${pgo} ${lto})
if(lto)
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND vcc_ldflags "-Wl,-cache_path_lto,${CMAKE_BINARY_DIR}/lto-cache")
  else()
    list(APPEND vcc_ldflags "-Wl,--thinlto-cache-dir=${CMAKE_BINARY_DIR}/lto-cache" -fuse-ld=lld)
  endif()
endif()
# The C++ front end's subset of C++ (doc/PLAN-cxx-spec.md, Conventions)
set(CPLUSPLUS_FLAGS -fno-rtti -Wold-style-cast ${vcc_werror_flag})
if(vcc_clang)
  list(APPEND CPLUSPLUS_FLAGS -Wglobal-constructors -Wexit-time-destructors)
endif()
endif() # (MSVC's flags above, the others' here)
# the host layer: <host/*.h> is include/host-posix/host or include/host-windows/host
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
  set(host_layer windows)
else()
  set(host_layer posix)
endif()
set(vcc_includes "${SRC}/include" "${SRC}/include/host-${host_layer}" "${GEN}")
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  list(APPEND vcc_includes "${SRC}/include/host-darwin") # <elf.h> (the suites read ELF files)
endif()

# The Makefile compiles a source by its path relative to src/, so __FILE__
# (VBUG's messages) is that path; a header found through -Iinclude keeps its
# absolute path, and so do the files a unity TU includes.  Map each source
# directory but include/ back to the relative path.
set(file_maps "")
if(NOT MSVC)
  if(vcc_clang)
    set(file_maps "-fdebug-compilation-dir=${SRC}")
  else()
    set(file_maps "-fdebug-prefix-map=${SRC}=.")
  endif()
  file(GLOB src_dirs LIST_DIRECTORIES true RELATIVE "${SRC}" "${SRC}/*")
  foreach(d IN LISTS src_dirs)
    if(IS_DIRECTORY "${SRC}/${d}" AND NOT d STREQUAL "include")
      list(APPEND file_maps "-ffile-prefix-map=${SRC}/${d}/=${d}/")
    endif()
  endforeach()
endif()

# One group of objects with vcc's flags; FLAGS is the Makefile's XFLAGS
function(vcc_objects name)
  cmake_parse_arguments(PARSE_ARGV 1 A "NO_FAST;UNITY" "" "SOURCES;FLAGS")
  add_library(${name} OBJECT ${A_SOURCES})
  target_include_directories(${name} PRIVATE ${vcc_includes})
  if(A_NO_FAST)
    set(flags ${vcc_cflags})
  else()
    set(flags ${vcc_fast} ${lto})
  endif()
  if(NOT A_UNITY)
    list(APPEND flags ${file_maps})
  endif()
  target_compile_options(${name} PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:${cxx_dialect} ${flags} ${A_FLAGS}>)
  add_dependencies(${name} builtin-registrations)
endfunction()

# A tool linked with the C driver (vcc links no C++ library)
function(vcc_tool name)
  cmake_parse_arguments(PARSE_ARGV 1 A "HOST_LIBS" "OUTPUT_NAME" "OBJECTS;LINK_FLAGS")
  add_executable(${name})
  foreach(lib IN LISTS A_OBJECTS)
    target_sources(${name} PRIVATE $<TARGET_OBJECTS:${lib}>)
  endforeach()
  if(NOT MSVC)
    set_target_properties(${name} PROPERTIES LINKER_LANGUAGE C)
  endif()
  if(A_OUTPUT_NAME)
    set_target_properties(${name} PROPERTIES OUTPUT_NAME ${A_OUTPUT_NAME})
  endif()
  if(A_LINK_FLAGS)
    target_link_options(${name} PRIVATE ${A_LINK_FLAGS})
  else()
    target_link_options(${name} PRIVATE ${vcc_ldflags} ${pthread_flag})
  endif()
  if(A_HOST_LIBS)
    target_link_libraries(${name} PRIVATE ${host_libs})
  endif()
endfunction()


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
# ---- generated builtin tables (tools/gen-builtin-registrations.py) ----
# A build-time generator only (never part of vcc itself): self-hosting
# (CMAKE_CXX_COMPILER=vcc) still builds it with a real host compiler, since
# C++ code generation does not implement exceptions yet (PLAN-vir-eh.md).
set(reader_SRC tools/clang-builtins/main.cpp tools/clang-builtins/reader.cpp tools/clang-builtins/arm.cpp)
if(VCC_BUILTIN_READER_CXX)
  # The reader stays at ${OUT}/clang-builtin-reader (bench/vcc-builtins.py finds it
  # there) and `clang-builtin-reader` stays a buildable target; the imported
  # executable the generators use has its own name.
  set(reader_bin "${OUT}/clang-builtin-reader")
  add_custom_command(OUTPUT ${reader_bin}
    COMMAND ${VCC_BUILTIN_READER_CXX} -std=c++23 -O2 -Wall -Wextra ${vcc_werror_flag}
            ${reader_SRC} -o ${reader_bin}
    DEPENDS ${reader_SRC} tools/clang-builtins/reader.h
    WORKING_DIRECTORY "${SRC}" COMMENT "Building clang-builtin-reader with ${VCC_BUILTIN_READER_CXX}")
  add_custom_target(clang-builtin-reader DEPENDS ${reader_bin})
  add_executable(clang-builtin-reader-imported IMPORTED GLOBAL)
  set_target_properties(clang-builtin-reader-imported PROPERTIES IMPORTED_LOCATION ${reader_bin})
  add_dependencies(clang-builtin-reader-imported clang-builtin-reader)
  set(reader_target clang-builtin-reader-imported)
else()
  add_executable(clang-builtin-reader ${reader_SRC})
  set(reader_target clang-builtin-reader)
  if(MSVC)
    target_compile_options(clang-builtin-reader PRIVATE /nologo /std:c++latest /permissive- /Zc:__cplusplus /utf-8 /EHsc /O2)
    target_compile_definitions(clang-builtin-reader PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  else()
    target_compile_options(clang-builtin-reader PRIVATE -std=c++23 -O2 -Wall -Wextra ${vcc_werror_flag})
  endif()
endif()
file(GLOB builtin_td CONFIGURE_DEPENDS "${SRC}/../contrib/clang-builtins/clang/include/clang/Basic/*.td")
set(BUILTIN_GENERATED
  ${GEN}/frontend/integer-builtins.inc ${GEN}/frontend/stdc-builtins.inc
  ${GEN}/frontend/cxx-builtins.inc ${GEN}/frontend/c/target-builtins.inc
  ${GEN}/frontend/c/builtin-stubs.inc ${GEN}/frontend/x86-instructions.inc)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(OUTPUT ${BUILTIN_GENERATED}
  COMMAND Python3::Interpreter tools/gen-builtin-registrations.py
          --reader $<TARGET_FILE:${reader_target}> --output-root ${GEN}
  DEPENDS ${reader_target} tools/gen-builtin-registrations.py ${builtin_td}
          frontend/c/builtins-registry.cpp
  WORKING_DIRECTORY "${SRC}" COMMENT "Generating the builtin tables")
add_custom_target(builtin-registrations DEPENDS ${BUILTIN_GENERATED})
add_custom_target(clang-builtin-reader-check
  COMMAND Python3::Interpreter ../bench/vcc-builtins.py --check-clang-reader
          --clang-reader $<TARGET_FILE:${reader_target}>
  COMMAND Python3::Interpreter tools/gen-builtin-registrations.py --check
          --reader $<TARGET_FILE:${reader_target}> --output-root ${GEN}
  DEPENDS builtin-registrations WORKING_DIRECTORY "${SRC}" USES_TERMINAL)

# ---- modules: their files, each compiled alone ----
# A module's internal header is parsed once (precompiled): the headers are ~30 %
# of a file's compile time.  The C++ front end's is sema.h, below.
set(cc_PCH frontend/c/cc-internal.h)
set(pp_PCH frontend/pp/pp-internal.h)
set(codegen_PCH codegen/codegen-internal.h)
set(driver_PCH driver/driver-internal.h)
set(as_PCH as/as-internal.h)
set(obj_PCH obj/objimpl.h)
set(vir_PCH vir/vir-internal.h)
function(vcc_module name)
  cmake_parse_arguments(PARSE_ARGV 1 A "" "" "FLAGS")
  vcc_objects(mod_${name} SOURCES ${${name}_SRC} FLAGS ${A_FLAGS})
  if(${name}_PCH)
    target_precompile_headers(mod_${name} PRIVATE "${SRC}/${${name}_PCH}")
  endif()
endfunction()
foreach(m cc pp codegen driver as obj vir)
  vcc_module(${m})
endforeach()
vcc_module(cplusplus FLAGS ${CPLUSPLUS_FLAGS})
# sema.h is 11k lines and in 138 files: parsed once (cold build 36 s -> 24 s)
target_precompile_headers(mod_cplusplus PRIVATE "${SRC}/include/frontend/cplusplus/sema.h")

# ---- object groups shared by the tools ----
vcc_objects(lib SOURCES ${LIB_SRC})
vcc_objects(lex SOURCES ${LEX_SRC})
set(LEX_OBJECT "")
if(LEX_ASM)
  vcc_objects(lex_asm SOURCES ${LEX_ASM})
  set(LEX_OBJECT lex_asm)
  # (compile_commands.json lists C and C++ only, as `make compile-commands` did)
  set_target_properties(lex_asm PROPERTIES EXPORT_COMPILE_COMMANDS OFF)
endif()
vcc_objects(as_files SOURCES ${AS_FILES})
vcc_objects(pp_files SOURCES ${PP_SRC})
vcc_objects(vira SOURCES ${VIRA_SRC})
vcc_objects(mod_gen SOURCES ${gen_SRC})
vcc_objects(cxxlower SOURCES ${cxxlower_SRC} FLAGS ${CPLUSPLUS_FLAGS})
vcc_objects(ld_files SOURCES ${LD_SRC})
set(AS_OBJ as_files mod_as mod_obj)
set(PP_OBJ pp_files mod_cc mod_pp mod_codegen mod_driver mod_vir mod_gen vira mod_cplusplus cxxlower)
# the ELF linker with main() for vlink, and without it (ld_main) for vtest
vcc_objects(ld_parts SOURCES ${LD_PARTS})
vcc_objects(ld_main SOURCES ld/vlink-main.cpp FLAGS -DVLD_MAIN)
set(VLINK_LD ld_parts ld_main)
set(LD_LIB ld_parts)

# ---- the tools (make vcc) ----
set(vxx_sources bin/v++/v++.cpp)
# malloc from the image zone while there is one (the C side's tables too)
if(VCC_HOST_GLIBC AND NOT san_flags AND NOT VCC_HOST_FILC)
  list(APPEND vxx_sources port/image-malloc.cpp)
endif()
vcc_objects(vxx_main SOURCES ${vxx_sources})
# v++ at a fixed address: an image of the front end's memory (doc/PLAN-pch.md
# P3) holds pointers to the binary's own data, valid in the next process
set(vxx_ld ${vcc_ldflags} ${pthread_flag})
if(host_arch STREQUAL "x86_64" AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT san_flags)
  list(APPEND vxx_ld -no-pie)
endif()
vcc_tool(v++ HOST_LIBS OBJECTS vxx_main lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ}
  LINK_FLAGS ${vxx_ld})
vcc_objects(virtest_files SOURCES bin/virtest/virtest.cpp bin/virtest/edit-test.cpp bin/virtest/gen-test.cpp)
# vtest: compile, link (vlink) and run many tests in one process (x86-64 and arm64 Linux)
set(vtest_dep "")
if(MSVC OR CMAKE_SYSTEM_NAME STREQUAL "Darwin" OR ((host_arch STREQUAL "x86_64" OR host_arch STREQUAL "aarch64") AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND VCC_HOST_GLIBC))
file(GLOB vtest_suite_files CONFIGURE_DEPENDS "${SRC}/bin/vtest/suite-*.cpp") # a suite is one file, self-registering
file(GLOB vtest_check_files CONFIGURE_DEPENDS "${SRC}/bin/vtest/check*.cpp") # a check is one file, self-registering
list(FILTER vtest_check_files EXCLUDE REGEX "check-forked-") # (the two ways to run a case in a process of its own: one is chosen below)
set(vtest_files bin/vtest/vtest.cpp bin/vtest/asm-shapes.cpp bin/vtest/suite.cpp bin/vtest/collect.cpp bin/vtest/host.cpp bin/vtest/host-cpu.cpp
  bin/vtest/expect.cpp bin/vtest/gcc-directives.cpp bin/vtest/msvc-run.cpp bin/vtest/snapshot.cpp bin/vtest/snapshot-elf.cpp bin/vtest/object-check.cpp bin/vtest/check.cpp bin/vtest/native.cpp bin/vtest/regex.cpp bin/vtest/source-check.cpp bin/vtest/spec-grammar.cpp bin/vtest/sema-claims.cpp
  ${vtest_suite_files} ${vtest_check_files})
if(MSVC)
  # (vtest reads ELF objects and images through include/host-windows/elf.h; the suites of Linux's process model are left out)
  set(vtest_windows_files ${vtest_files})
  set(vtest_unavailable host-dispatch stress vlink-dyn vir-run-check vir-roundtrip vir-equiv vir-equiv-a64)
  list(FILTER vtest_windows_files EXCLUDE REGEX "suite-(host-dispatch|stress|vlink-dyn|vir-run-check|vir-roundtrip|vir-equiv)\\.cpp$")
  set(vtest_files ${vtest_windows_files} bin/vtest/check-forked-windows.cpp bin/vtest/image-windows.cpp)
  set(vtest_link "")
else()
  if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND vtest_files bin/vtest/macho-run.cpp)
  endif()
  list(APPEND vtest_files bin/vtest/check-forked-posix.cpp)
  set(vtest_link -pthread -ldl -lm)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND vtest_link -pie) # (position independent: the images it runs map at their own addresses, 0x200000 for a fixed one)
  endif()
endif()
vcc_objects(vtest_main SOURCES ${vtest_files})
vcc_tool(vtest HOST_LIBS OBJECTS vtest_main virtest_files lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ} ${LD_LIB} ld_files
  LINK_FLAGS ${vcc_ldflags} ${vtest_link})
  set(vtest_dep vtest)
endif()
vcc_objects(vasm_main SOURCES bin/vasm/vasm.cpp)
vcc_tool(vasm OBJECTS vasm_main lib ${AS_OBJ}
  LINK_FLAGS ${vcc_ldflags})
vcc_objects(virtest_main SOURCES bin/virtest/virtest-main.cpp)
vcc_tool(virtest HOST_LIBS OBJECTS virtest_main virtest_files lib mod_vir mod_gen
  LINK_FLAGS ${vcc_ldflags})
vcc_objects(viralloc_main SOURCES bin/viralloc/viralloc.cpp)
vcc_objects(synthetic_target SOURCES vir/synthetic-target.cpp)
vcc_tool(viralloc HOST_LIBS OBJECTS viralloc_main vira synthetic_target lib mod_vir
  LINK_FLAGS ${vcc_ldflags})
vcc_tool(vlink OBJECTS ${VLINK_LD} lib ld_files)
if(NOT MSVC)
  add_custom_command(TARGET vlink POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E create_symlink vlink "${OUT}/vobjcopy"
    COMMAND ${CMAKE_COMMAND} -E create_symlink vlink "${OUT}/vnm")
endif()
if(NOT MSVC) # (the PMC counters are Apple's and Linux's)
# lextest: -mno-outline on arm64 (stable code layout for PMC runs), no LTO;
# x86 has no machine outliner, so a build without LTO reuses the objects
set(lextest_SRC bin/lextest/lextest.cpp port/darwin/pmc.cpp)
if(host_arch STREQUAL "x86_64" AND NOT lto)
  vcc_objects(lextest_main SOURCES ${lextest_SRC})
  vcc_tool(lextest OBJECTS lextest_main lex lib ${LEX_OBJECT}
    LINK_FLAGS -O3 ${san_flags} ${san_ld} ${pgo} -pthread)
else()
  set(no_outline "")
  if(NOT host_arch STREQUAL "x86_64")
    set(no_outline -mno-outline)
  endif()
  set(lextest_lex_SRC ${LEX_SRC} ${LIB_SRC})
  add_library(lextest_objs OBJECT ${lextest_SRC} ${lextest_lex_SRC})
  target_include_directories(lextest_objs PRIVATE ${vcc_includes})
  target_compile_options(lextest_objs PRIVATE ${cxx_dialect} ${vcc_fast} ${no_outline})
  set(lextest_objects lextest_objs)
  list(APPEND lextest_objects ${LEX_OBJECT})
  vcc_tool(lextest OBJECTS ${lextest_objects}
    LINK_FLAGS -O3 ${san_flags} ${san_ld} ${pgo} -pthread)
endif()
endif()
# task-test: the unit test of port/task.cpp
set_source_files_properties(test/port/task-test.c PROPERTIES LANGUAGE CXX)
vcc_objects(task_test_main SOURCES test/port/task-test.c)
vcc_objects(task_port SOURCES port/task.cpp)
vcc_objects(task_fail SOURCES common/fail.cpp)
vcc_tool(task-test OBJECTS task_test_main task_port task_fail)
# process-test: port::process_run keeps argument boundaries and the exit code (ctest process-test)
vcc_objects(process_test_main SOURCES test/port/process-test.cpp)
vcc_tool(process-test OBJECTS process_test_main)
# vcc: every tool, the default target
# ---- libvcc.a: what vcc's own link of a host program needs of GCC's libgcc and
# crtbegin.o on x86-64 Linux (128-bit division and float conversions, __dso_handle, the unwinder), from src/runtime
# (the sources of libvccrt.a)
set(libvcc_dep "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  add_library(libvcc STATIC runtime/integer-divide.c runtime/integer-float-convert.c
    runtime/float-rounding.c runtime/float-encoding.c runtime/linux/dso-handle.c
    runtime/linux/unwind.c runtime/linux/unwind-x86_64.S)
  set_target_properties(libvcc PROPERTIES OUTPUT_NAME vcc ARCHIVE_OUTPUT_DIRECTORY "${OUT}")
  target_compile_options(libvcc PRIVATE -Wall -Wextra ${vcc_werror_flag} -O2 -ffreestanding -fno-builtin -fno-stack-protector -nostdinc)
  target_include_directories(libvcc PRIVATE runtime)
  set(libvcc_dep libvcc)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  # macOS arm64: libvcc.a beside the tools, the helpers libSystem lacks (___truncsfbf2 ...), linked into every
  # program by vlink's Mach-O linker (members only for the symbols a program leaves undefined)
  add_library(libvcc STATIC runtime/small-float-convert.c runtime/float-rounding.c runtime/float-encoding.c
    runtime/complex-arithmetic.c runtime/real-math.c runtime/libm-apple.c)
  set_target_properties(libvcc PROPERTIES OUTPUT_NAME vcc ARCHIVE_OUTPUT_DIRECTORY "${OUT}")
  target_compile_options(libvcc PRIVATE -Wall -Wextra ${vcc_werror_flag} -O2 -ffreestanding -fno-builtin -fno-stack-protector -nostdinc)
  target_include_directories(libvcc PRIVATE runtime)
  set(libvcc_dep libvcc)
endif()
if(TARGET vtest AND TARGET libvcc)
  add_dependencies(vtest libvcc) # (the images vtest links take libvcc.a)
endif()

# vccrt.lib for x86_64-pc-windows-msvc: the helpers generated code calls, compiled by v++, archived by lib.exe,
# found by vlink beside itself.  Also on Linux (a host that builds the Windows target's programs for Wine),
# where the archive is ar's
set(vccrt_msvc_dep "")
if(MSVC OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(vccrt_objects "")
  foreach(helper integer-divide.c integer-shift.c integer-float-convert.c integer-power.c small-float-convert.c
      complex-arithmetic.c float-rounding.c float-encoding.c quad-arithmetic.c quad-compare.c quad-convert.c
      real-math.c libc-missing.c bzero.c cxa-support.c cpu-model.c cpuid.S stack-probe.S seh-handler.c seh-pad.S
      static-guard.c)
    set(object "${CMAKE_BINARY_DIR}/vccrt/${helper}.obj")
    add_custom_command(OUTPUT "${object}"
      COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/vccrt"
      COMMAND "${OUT}/v++${CMAKE_EXECUTABLE_SUFFIX}" --target=x86_64-pc-windows-msvc -O2 -ffreestanding -fno-builtin -c
              "${SRC}/runtime/${helper}" -o "${object}"
      DEPENDS v++ "${SRC}/runtime/${helper}" "${SRC}/runtime/runtime-internal.h" VERBATIM)
    list(APPEND vccrt_objects "${object}")
  endforeach()
  if(MSVC)
    set(vccrt_archive "${CMAKE_AR}" /nologo "/OUT:${OUT}/vccrt.lib")
  else()
    set(vccrt_archive "${CMAKE_AR}" rcs "${OUT}/vccrt.lib")
  endif()
  add_custom_command(OUTPUT "${OUT}/vccrt.lib"
    COMMAND ${CMAKE_COMMAND} -E remove -f "${OUT}/vccrt.lib"
    COMMAND ${vccrt_archive} ${vccrt_objects}
    DEPENDS ${vccrt_objects} VERBATIM)
  add_custom_target(vccrt-msvc DEPENDS "${OUT}/vccrt.lib")
  set(vccrt_msvc_dep vccrt-msvc)
  if(TARGET vtest)
    add_dependencies(vtest vccrt-msvc) # (the images vtest links take vccrt.lib)
  endif()
endif()

set(vcc_all ${libvcc_dep} ${vccrt_msvc_dep} compile-commands ${vtest_dep} v++ vlink vasm virtest viralloc task-test process-test)
if(NOT MSVC)
  list(APPEND vcc_all lextest)
endif()
add_custom_target(vcc ALL DEPENDS ${vcc_all})

if(NOT MSVC) # vbuild, vccrt: not on Windows yet
# ---- vbuild: a drop-in ninja (doc/PLAN-build.md), hosted C++20 ----
add_executable(vbuild EXCLUDE_FROM_ALL bin/vbuild/main.cpp bin/vbuild/manifest.cpp
  bin/vbuild/build.cpp bin/vbuild/prefix.cpp bin/vbuild/server.cpp bin/vbuild/scan.cpp
  bin/vbuild/link.cpp)
foreach(lib lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ} ${LD_LIB} ld_files)
  target_sources(vbuild PRIVATE $<TARGET_OBJECTS:${lib}>)
endforeach()
target_include_directories(vbuild PRIVATE "${SRC}/include" "${SRC}/include/host-${host_layer}")
target_compile_options(vbuild PRIVATE -std=c++23 -O2 -g -Wall -Wextra ${vcc_werror_flag} -pthread)
target_link_options(vbuild PRIVATE ${vcc_ldflags} -pthread)
target_link_libraries(vbuild PRIVATE ${host_libs})

# ---- vccrt: libvccrt.a for x86_64-w64-mingw32 (runtime/build.sh) ----
# Windows is switched off (VCC_WIN64=OFF) since 2026-12-03: VIR, the only code
# generator, has no Windows long double yet, so the library does not compile.
option(VCC_WIN64 "build the Windows x64 run-time library (vccrt)" OFF)
if(VCC_WIN64)
set(vccrt_env "")
set(vccrt_deps v++)
if(VCCRT_CC)
  list(APPEND vccrt_env "CC=${VCCRT_CC}")
endif()
if(VCCRT_AR)
  list(APPEND vccrt_env "AR=${VCCRT_AR}")
else()
  list(APPEND vccrt_deps v++ vasm)
endif()
add_custom_target(vccrt
  COMMAND ${CMAKE_COMMAND} -E env ${vccrt_env} "VCC_BIN=${OUT}" sh runtime/build.sh "${OUT}/vccrt"
  DEPENDS ${vccrt_deps} WORKING_DIRECTORY "${SRC}" USES_TERMINAL VERBATIM)
else()
add_custom_target(vccrt
  COMMAND ${CMAKE_COMMAND} -E echo "vccrt: Windows is switched off (-DVCC_WIN64=ON to build it)"
  VERBATIM)
endif()

endif()

# ---- compile_commands.json for editors, at the Makefile's place ----
add_custom_target(compile-commands
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_BINARY_DIR}/compile_commands.json"
          "${OUT}/compile_commands.json"
  DEPENDS builtin-registrations VERBATIM)

if(NOT MSVC) # the syntax checks and the fuzzers use clang's flags
# ---- each file alone: cplusplus-check, vcc-cxx-check ----
function(vcc_syntax_check target)
  cmake_parse_arguments(PARSE_ARGV 1 A "" "" "SOURCES;FLAGS")
  set(stamps "")
  foreach(f IN LISTS A_SOURCES)
    set(stamp "${CMAKE_BINARY_DIR}/${target}/${f}.ok")
    add_custom_command(OUTPUT "${stamp}"
      COMMAND ${A_FLAGS} "${SRC}/${f}"
      COMMAND ${CMAKE_COMMAND} -E touch "${stamp}"
      DEPENDS "${SRC}/${f}" builtin-registrations
      IMPLICIT_DEPENDS CXX "${SRC}/${f}"
      COMMENT "${target}: ${f}" VERBATIM)
    list(APPEND stamps "${stamp}")
  endforeach()
  add_custom_target(${target} DEPENDS ${stamps})
endfunction()
set(inc_flags "")
foreach(d IN LISTS vcc_includes)
  list(APPEND inc_flags "-I${d}")
endforeach()
vcc_syntax_check(cplusplus-check SOURCES ${cplusplus_SRC} ${cxxlower_SRC}
  FLAGS ${CMAKE_CXX_COMPILER} -x c++ ${cxx_dialect} ${vcc_fast} ${inc_flags} ${CPLUSPLUS_FLAGS} -fsyntax-only)
vcc_glob(bin_SRC bin/*/*.cpp)
set(cxx_check_SRC ${as_SRC} ${AS_FILES} ${obj_SRC} ${LIB_SRC} ${LEX_SRC} ${PP_SRC}
  ${cc_SRC} ${pp_SRC} ${codegen_SRC} ${driver_SRC} ${vir_SRC} ${gen_SRC} ${VIRA_SRC}
  vir/synthetic-target.cpp ${LD_SRC} ${ld_SRC} ${bin_SRC} port/darwin/pmc.cpp)
list(REMOVE_DUPLICATES cxx_check_SRC)
list(SORT cxx_check_SRC)
set(check_flags -Wpedantic -Werror -ferror-limit=0 -fsyntax-only)
vcc_syntax_check(vcc-cxx-check-c SOURCES ${cxx_check_SRC}
  FLAGS ${CMAKE_C_COMPILER} -x c -std=c11 ${vcc_fast} ${inc_flags} -Wc++-compat ${check_flags})
vcc_syntax_check(vcc-cxx-check-cxx SOURCES ${cxx_check_SRC}
  FLAGS ${CMAKE_CXX_COMPILER} -x c++ ${cxx_dialect} ${vcc_fast} ${inc_flags} ${check_flags})
add_custom_target(vcc-cxx-check DEPENDS vcc-cxx-check-c vcc-cxx-check-cxx)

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
vcc_fuzzer(fuzz-pp test/fuzz/fuzz-pp.c ${pp_SRC} frontend/pp/dircache.cpp)
vcc_fuzzer(fuzz-diag test/fuzz/fuzz-diag.c ${pp_SRC} frontend/pp/dircache.cpp)
add_custom_target(fuzz DEPENDS fuzz-lex fuzz-pp fuzz-diag)
# compile_commands.json holds the compiles of vcc (as `make vcc` ran them), not
# the fuzz targets', vbuild's or the offline reader's own, nor task-test's
# second port/task.cpp
set_target_properties(fuzz-lex fuzz-pp fuzz-diag vbuild task_port task_fail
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
  DEPENDS fuzz WORKING_DIRECTORY "${SRC}" USES_TERMINAL)
add_custom_target(fuzz-diff
  COMMAND test/fuzz/pp-diff.py -j 4 test/fuzz/regress/pp test/fuzz/seeds/pp
  DEPENDS v++ WORKING_DIRECTORY "${SRC}" USES_TERMINAL)
endif()
include(tests.cmake)
if(NOT MSVC) # (the CI jobs of Linux and macOS: sh wrappers)
  include(ci-tests.cmake)
endif()
