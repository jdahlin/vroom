# The programs: v++, vtest, vlink, vasm, virtest, viralloc, lextest, the unit tests.
# ---- the tools (make vcc) ----
# vcc and v++: clang's and clang++'s command line on the library (vroom/).  One program: its name says which.
# What runs one command is vtest's too
vcc_objects(driver SOURCES bin/driver/process-line.cpp bin/driver/output.cpp)
vcc_objects(vxx_program SOURCES bin/v++/program.cpp bin/v++/debug-bundle.cpp)
vcc_objects(vxx_in_process SOURCES bin/v++/in-process.cpp)
vcc_objects(vxx_main SOURCES bin/v++/v++.cpp bin/v++/batch.cpp bin/v++/zone-malloc.cpp)
set(vxx_ld ${vcc_ldflags} ${pthread_flag})
# at a fixed address, as vrustc below: an image of the analysed library points into the compiler's own data
# (port/image-zone.h); and every function of the C library is bound before it is made
set(vxx_fixed "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT san_flags)
  set(vxx_fixed -no-pie -Wl,-z,now)
endif()
vcc_tool(v++ HOST_LIBS OBJECTS vxx_main vxx_program driver ${VROOM_OBJ} LINK_FLAGS ${vxx_ld} ${vxx_fixed})
add_custom_command(TARGET v++ POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy
  $<TARGET_FILE:v++> $<TARGET_FILE_DIR:v++>/vcc${CMAKE_EXECUTABLE_SUFFIX})
# vrustc: rustc's command line on the library
vcc_objects(vrustc_main SOURCES bin/vrustc/vrustc.cpp)
set(vrustc_ld ${vxx_ld})
# at a fixed address: Rust's library is mapped as an earlier process left it, with
# pointers into the compiler's own data (frontend/rust/library-image.h)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT san_flags)
  list(APPEND vrustc_ld -no-pie)
endif()
vcc_tool(vrustc HOST_LIBS OBJECTS vrustc_main driver ${VROOM_OBJ} LINK_FLAGS ${vrustc_ld})
vcc_objects(virtest_files SOURCES bin/virtest/virtest.cpp bin/virtest/edit-test.cpp bin/virtest/binary-test.cpp bin/virtest/gen-test.cpp
  bin/virtest/program-test.cpp bin/virtest/rule-units.cpp bin/virtest/loop-shapes.cpp)
# vtest: compile, link (vlink) and run many tests in one process (x86-64 and arm64 Linux)
set(vtest_dep "")
if(MSVC OR CMAKE_SYSTEM_NAME STREQUAL "Darwin" OR ((host_arch STREQUAL "x86_64" OR host_arch STREQUAL "aarch64") AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND VCC_HOST_GLIBC))
file(GLOB vtest_suite_files CONFIGURE_DEPENDS "${SRC}/bin/vtest/suite-*.cpp") # a suite is one file, self-registering
file(GLOB vtest_check_files CONFIGURE_DEPENDS "${SRC}/bin/vtest/check*.cpp") # a check is one file, self-registering
list(FILTER vtest_check_files EXCLUDE REGEX "check-forked-") # (the two ways to run a case in a process of its own: one is chosen below)
set(vtest_files bin/vtest/vtest.cpp bin/vtest/fpu-state.cpp bin/vtest/asm-shapes.cpp bin/vtest/suite.cpp bin/vtest/run-record.cpp bin/vtest/intrinsic-table.cpp bin/vtest/arm-intrinsics.cpp
    bin/vtest/named-run.cpp bin/vtest/test-list.cpp bin/vtest/text.cpp bin/vtest/cli.cpp bin/vtest/option.cpp bin/vtest/fixture.cpp bin/vtest/collector.cpp bin/vtest/directive.cpp bin/vtest/vir-diff.cpp bin/vtest/vir-functions.cpp bin/vtest/virtest-text.cpp
    bin/vtest/run-definitions.cpp bin/vtest/collect.cpp bin/vtest/host.cpp bin/vtest/wasm-target.cpp bin/vtest/wasm-module.cpp bin/vtest/host-cpu.cpp
  bin/vtest/expect.cpp bin/vtest/gcc-directives.cpp bin/vtest/verify-directives.cpp bin/vtest/msvc-run.cpp bin/vtest/snapshot.cpp bin/vtest/snapshot-elf.cpp bin/vtest/object-check.cpp bin/vtest/check.cpp bin/vtest/native.cpp bin/vtest/regex.cpp bin/vtest/source-check.cpp bin/vtest/spec-grammar.cpp bin/vtest/sema-inventory.cpp
  ${vtest_suite_files} ${vtest_check_files})
if(MSVC)
  # (vtest reads ELF objects and images through include/host-elf/elf.h; the suites of Linux's process model are left out)
  set(vtest_windows_files ${vtest_files})
  set(vtest_unavailable host-dispatch stress vlink-dyn vir-run-check vir-roundtrip vir-equiv vir-equiv-a64 vir-slots vir-random check-accounting interrupt probe-barrier probe-crash probe-outcomes s1-acceptance vbuild-boundary vbuild-modules)
  list(FILTER vtest_windows_files EXCLUDE REGEX "suite-(check-accounting|host-dispatch|stress|vlink-dyn|vir-run-check|vir-roundtrip|vir-equiv|vir-slots|vir-random|interrupt|probe-barrier|probe-crash|probe-outcomes|s1-acceptance|vbuild-boundary|vbuild-modules)\\.cpp$")
  list(FILTER vtest_windows_files EXCLUDE REGEX "(vir-functions|virtest-text)\\.cpp$") # (of the vir-slots and vir-random suites)
  set(vtest_files ${vtest_windows_files} bin/vtest/check-forked-windows.cpp bin/vtest/image-windows.cpp)
  set(vtest_link "")
else()
  if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND vtest_files bin/vtest/macho-run.cpp)
  endif()
  # Run each standalone C probe in the worker itself. The numeric prefix
  # preserves canonical fail-fast order without a separate case list.
  file(GLOB probes CONFIGURE_DEPENDS "${SRC}/test/vtest-outcomes/*.c")
  set(probe_decls "")
  set(probe_rows "")
  foreach(source IN LISTS probes)
    get_filename_component(stem "${source}" NAME_WE)
    string(REGEX REPLACE "^[0-9]+-" "" id "${stem}")
    string(MAKE_C_IDENTIFIER "vtest_probe_${stem}" entry)
    set_source_files_properties("${source}" PROPERTIES COMPILE_DEFINITIONS "main=${entry}")
    string(APPEND probe_decls "extern \"C\" int ${entry}(void);\n")
    string(APPEND probe_rows "    {.file = \"${stem}.c\", .id = \"${id}\", .run = ${entry}},\n")
  endforeach()
  # (vtest-probes.h: the probes' entry points and one row per probe)
  string(CONCAT probe_header
    "/* Generated by src/cmake/tools.cmake from src/test/vtest-outcomes. */\n"
    "#pragma once\n\n#include <array>\n\n${probe_decls}\n"
    "namespace vtest_suite\n{\n"
    "struct CompiledProbe {\n    const char *file;\n    const char *id;\n    int (*run)();\n};\n\n"
    "inline constexpr auto compiled_probes = std::to_array<CompiledProbe>({\n${probe_rows}});\n"
    "} // namespace vtest_suite\n")
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/vtest-probes.h" CONTENT "${probe_header}")
  list(APPEND vtest_files ${probes} bin/vtest/check-forked-posix.cpp)
  set(vtest_link -pthread -ldl -lm)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND vtest_link -pie) # (position independent: the images it runs map at their own addresses, 0x200000 for a fixed one)
  endif()
endif()
# (the suites that import vir, a group of their own)
set(vtest_vir_files ${vtest_files})
list(FILTER vtest_vir_files INCLUDE REGEX "suite-vir(-diff|-mutate|-random|-roundtrip|-run-check)?\\.cpp$|vir-coverage\\.cpp$")
list(REMOVE_ITEM vtest_files ${vtest_vir_files})
vcc_objects(vtest_vir SOURCES ${vtest_vir_files})
target_include_directories(vtest_vir PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
vcc_objects(vtest_main SOURCES ${vtest_files})
# (nearly all include it: parsed once, and the C library's headers in one order,
# which their declarations go by, so that vbuild --share-headers can share)
vcc_precompile_header(vtest_main "${SRC}/bin/vtest/suite.h")
target_include_directories(vtest_main PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
vcc_tool(vtest HOST_LIBS OBJECTS vtest_main vtest_vir virtest_files vxx_in_process vxx_program driver ${VROOM_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${vtest_link})
  set(vtest_dep vtest)
else()
  # (no suites on this host: a vtest that runs the test list, `vtest --tests`, and nothing else)
  vcc_objects(vtest_runner SOURCES bin/vtest/test-list-main.cpp bin/vtest/test-list.cpp bin/vtest/text.cpp bin/vtest/regex.cpp)
  vcc_tool(vtest HOST_LIBS OBJECTS vtest_runner lib)
endif()
vcc_objects(vasm_main SOURCES bin/vasm/vasm.cpp)
vcc_tool(vasm OBJECTS vasm_main lib ${AS_OBJ}
  LINK_FLAGS ${vcc_ldflags})
vcc_objects(virtest_main SOURCES bin/virtest/virtest-main.cpp)
vcc_tool(virtest HOST_LIBS OBJECTS virtest_main virtest_files lib mod_vir mod_gen vir_interface
  LINK_FLAGS ${vcc_ldflags})
vcc_objects(viralloc_main SOURCES bin/viralloc/viralloc.cpp)
vcc_objects(synthetic_target SOURCES vir/synthetic-target.cpp)
vcc_tool(viralloc HOST_LIBS OBJECTS viralloc_main vira synthetic_target lib mod_vir vir_interface
  LINK_FLAGS ${vcc_ldflags})
vcc_cxx_module(diag USERS mod_diag)
vcc_cxx_module(obj USERS mod_obj)
vcc_cxx_module(as USERS mod_as)
vcc_cxx_module(pp USERS mod_pp)
vcc_cxx_module(ld USERS ld_parts)
vcc_cxx_module(cc USERS mod_cc)
vcc_cxx_module(codegen USERS mod_codegen)
vcc_cxx_module(cplusplus USERS mod_cplusplus)
vcc_cxx_module(rust USERS mod_rust)
vcc_cxx_module(vir USERS virtest_files viralloc_main mod_gen mod_codegen_importers)
if(TARGET vtest_vir)
  vcc_cxx_module_users(vir vtest_vir)
endif()
# (with the compiler, for the objects of v++ -flto)
vcc_objects(vlink_main SOURCES bin/vlink/vlink.cpp)
vcc_tool(vlink HOST_LIBS OBJECTS vlink_main ${VROOM_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
if(NOT MSVC)
  add_custom_command(TARGET vlink POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E create_symlink vlink "${OUT}/vobjcopy"
    COMMAND ${CMAKE_COMMAND} -E create_symlink vlink "${OUT}/vnm")
endif()
if(NOT MSVC) # (the PMC counters are Apple's and Linux's)
# lextest: -mno-outline on arm64 (stable code layout for PMC runs; GCC has no outliner), no LTO;
# x86 has no machine outliner, so a build without LTO reuses the objects
set(lextest_SRC bin/lextest/lextest.cpp port/darwin/pmc.cpp)
if(host_arch STREQUAL "x86_64" AND NOT lto)
  vcc_objects(lextest_main SOURCES ${lextest_SRC})
  vcc_tool(lextest OBJECTS lextest_main lex lib ${LEX_OBJECT}
    LINK_FLAGS -O3 ${san_flags} ${san_ld} ${pgo} -pthread)
else()
  set(no_outline "")
  if(NOT host_arch STREQUAL "x86_64" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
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
# pp-cxx-token-test: the preprocessor's C++ token call (the test pp-cxx-token)
vcc_objects(pp_cxx_token_test_main SOURCES test/pp/cxx-token-test.cpp)
vcc_tool(pp-cxx-token-test HOST_LIBS OBJECTS pp_cxx_token_test_main lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# lex-tokens-release-test: the lexer's tokens given back and lexed again (the test lex-tokens-release)
vcc_objects(lex_tokens_release_test_main SOURCES test/lex/tokens-release-test.cpp)
vcc_tool(lex-tokens-release-test HOST_LIBS OBJECTS lex_tokens_release_test_main lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# command-lines-test: v++ on command lines that gave a wrong result without a message
vcc_objects(command_lines_test_main SOURCES test/driver/command-lines-test.cpp)
vcc_tool(command-lines-test HOST_LIBS OBJECTS command_lines_test_main vxx_in_process vxx_program driver ${VROOM_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# windows-arm64-image-test: an arm64 Windows program linked by vlink, followed through its image
vcc_objects(windows_arm64_image_test_main SOURCES test/driver/windows-arm64-image-test.cpp)
vcc_tool(windows-arm64-image-test HOST_LIBS OBJECTS windows_arm64_image_test_main vxx_in_process vxx_program driver ${VROOM_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# link-time-test: programs of -flto's objects, linked by vlink and by the library, and run
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  vcc_objects(link_time_test_main SOURCES test/driver/link-time-test.cpp)
  vcc_tool(link-time-test HOST_LIBS OBJECTS link_time_test_main vxx_in_process vxx_program driver ${VROOM_OBJ}
    LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
  set(link_time_test_dep link-time-test)
endif()
# sema-model-test: sema's storage checks that only a failing program reaches
vcc_objects(sema_model_test_main SOURCES test/cxx/sema-model-test.cpp
  test/cxx/sema-model-test-main.cpp)
vcc_cxx_module_users(cplusplus sema_model_test_main)
vcc_tool(sema-model-test HOST_LIBS OBJECTS sema_model_test_main lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# vroom-library-test: the library's planning and defaults, and that a stub says so
vcc_objects(vroom_library_test_main SOURCES test/vroom/library-test.cpp)
vcc_tool(vroom-library-test HOST_LIBS OBJECTS vroom_library_test_main ${VROOM_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# vroom-scheduler-test: a small build on the library's public interface
vcc_objects(vroom_scheduler_test_main SOURCES test/vroom/scheduler-test.cpp)
vcc_tool(vroom-scheduler-test HOST_LIBS OBJECTS vroom_scheduler_test_main ${VROOM_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# vroom-toolchain-test: finding a toolchain on made-up systems
vcc_objects(vroom_toolchain_test_main SOURCES test/vroom/toolchain-test.cpp)
vcc_tool(vroom-toolchain-test HOST_LIBS OBJECTS vroom_toolchain_test_main ${VROOM_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# vroom-compile-test: the library's compile: its outputs, messages, dependencies, and many at a time
vcc_objects(vroom_compile_test_main SOURCES test/vroom/compile-test.cpp)
vcc_tool(vroom-compile-test HOST_LIBS OBJECTS vroom_compile_test_main ${VROOM_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# vroom-link-test: the library's link against the linkers it runs
vcc_objects(vroom_link_test_main SOURCES test/vroom/link-test.cpp)
vcc_tool(vroom-link-test HOST_LIBS OBJECTS vroom_link_test_main ${VROOM_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# vroom-archive-test: the library's archives against llvm-ar's recorded ones
vcc_objects(vroom_archive_test_main SOURCES test/vroom/archive-test.cpp)
vcc_tool(vroom-archive-test HOST_LIBS OBJECTS vroom_archive_test_main ${VROOM_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# clang-command-test: the clang front end's reading of a command line
vcc_objects(clang_command_test_main SOURCES test/command/clang-command-test.cpp)
vcc_tool(clang-command-test HOST_LIBS OBJECTS clang_command_test_main ${VROOM_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# rustc-command-test: the same for rustc's, and the records of crates
vcc_objects(rustc_command_test_main SOURCES test/command/rustc-command-test.cpp)
vcc_tool(rustc-command-test HOST_LIBS OBJECTS rustc_command_test_main ${VROOM_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# task-test: the unit test of port/task.cpp
set_source_files_properties(test/port/task-test.c PROPERTIES LANGUAGE CXX)
vcc_objects(task_test_main SOURCES test/port/task-test.c)
vcc_objects(task_port SOURCES port/task.cpp)
vcc_objects(task_fail SOURCES common/fail.cpp port/failure.cpp)
vcc_tool(task-test OBJECTS task_test_main task_port task_fail)
# process-test: port::process_run keeps argument boundaries and the exit code (the test process-test)
vcc_objects(process_test_main SOURCES test/port/process-test.cpp)
vcc_tool(process-test OBJECTS process_test_main)
# seh-handler-test: Windows' exception handler (runtime/seh-handler.c) against a stand-in for its unwinder
# (x86-64 Linux alone: the runtime's header has __float128, __int128 and _Float16, which cl and other hosts lack)
set(seh_handler_test_dep "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  vcc_objects(seh_handler_test_main SOURCES test/runtime/seh-handler-test.c)
  vcc_tool(seh-handler-test OBJECTS seh_handler_test_main)
  set(seh_handler_test_dep seh-handler-test)
endif()
# windows-unwind-tables-test: every C file of vccrt.lib has unwind tables
vcc_objects(windows_unwind_tables_test_main SOURCES test/runtime/windows-unwind-tables-test.cpp common/archive-reader.cpp)
vcc_tool(windows-unwind-tables-test OBJECTS windows_unwind_tables_test_main)
# vcc: every tool, the default target
