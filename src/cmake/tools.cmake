# The programs: v++, vtest, vlink, vasm, virtest, viralloc, lextest, the unit tests.
# ---- the tools (make vcc) ----
set(vxx_sources bin/v++/v++.cpp)
vcc_objects(vxx_main SOURCES ${vxx_sources})
set(vxx_ld ${vcc_ldflags} ${pthread_flag})
vcc_tool(v++ HOST_LIBS OBJECTS vxx_main lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ}
  LINK_FLAGS ${vxx_ld})
vcc_objects(virtest_files SOURCES bin/virtest/virtest.cpp bin/virtest/edit-test.cpp bin/virtest/gen-test.cpp
  bin/virtest/program-test.cpp bin/virtest/rule-units.cpp bin/virtest/loop-shapes.cpp)
# vtest: compile, link (vlink) and run many tests in one process (x86-64 and arm64 Linux)
set(vtest_dep "")
if(MSVC OR CMAKE_SYSTEM_NAME STREQUAL "Darwin" OR ((host_arch STREQUAL "x86_64" OR host_arch STREQUAL "aarch64") AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND VCC_HOST_GLIBC))
file(GLOB vtest_suite_files CONFIGURE_DEPENDS "${SRC}/bin/vtest/suite-*.cpp") # a suite is one file, self-registering
file(GLOB vtest_check_files CONFIGURE_DEPENDS "${SRC}/bin/vtest/check*.cpp") # a check is one file, self-registering
list(FILTER vtest_check_files EXCLUDE REGEX "check-forked-") # (the two ways to run a case in a process of its own: one is chosen below)
set(vtest_files bin/vtest/vtest.cpp bin/vtest/fpu-state.cpp bin/vtest/asm-shapes.cpp bin/vtest/suite.cpp bin/vtest/run-record.cpp
    bin/vtest/named-run.cpp bin/vtest/test-list.cpp bin/vtest/text.cpp bin/vtest/cli.cpp bin/vtest/option.cpp bin/vtest/fixture.cpp bin/vtest/collector.cpp bin/vtest/directive.cpp bin/vtest/vir-diff.cpp bin/vtest/vir-functions.cpp bin/vtest/virtest-text.cpp
    bin/vtest/run-definitions.cpp bin/vtest/collect.cpp bin/vtest/host.cpp bin/vtest/host-cpu.cpp
  bin/vtest/expect.cpp bin/vtest/gcc-directives.cpp bin/vtest/verify-directives.cpp bin/vtest/msvc-run.cpp bin/vtest/snapshot.cpp bin/vtest/snapshot-elf.cpp bin/vtest/object-check.cpp bin/vtest/check.cpp bin/vtest/native.cpp bin/vtest/regex.cpp bin/vtest/source-check.cpp bin/vtest/spec-grammar.cpp bin/vtest/sema2-inventory.cpp
  ${vtest_suite_files} ${vtest_check_files})
if(MSVC)
  # (vtest reads ELF objects and images through include/host-elf/elf.h; the suites of Linux's process model are left out)
  set(vtest_windows_files ${vtest_files})
  set(vtest_unavailable host-dispatch stress vlink-dyn vir-run-check vir-roundtrip vir-equiv vir-equiv-a64 vir-slots vir-random check-accounting interrupt probe-barrier probe-crash probe-outcomes s1-acceptance)
  list(FILTER vtest_windows_files EXCLUDE REGEX "suite-(check-accounting|host-dispatch|stress|vlink-dyn|vir-run-check|vir-roundtrip|vir-equiv|vir-slots|vir-random|interrupt|probe-barrier|probe-crash|probe-outcomes|s1-acceptance)\\.cpp$")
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
    string(APPEND probe_rows "  OutcomeProbe{.file = \"${stem}.c\", .id = \"${id}\", .run = ${entry}},\n")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/vtest-probes.inc" CONTENT
    "${probe_decls}static constexpr std::array compiled_probes = {\n${probe_rows}};\n")
  list(APPEND vtest_files ${probes} bin/vtest/check-forked-posix.cpp)
  set(vtest_link -pthread -ldl -lm)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND vtest_link -pie) # (position independent: the images it runs map at their own addresses, 0x200000 for a fixed one)
  endif()
endif()
vcc_objects(vtest_main SOURCES ${vtest_files})
target_include_directories(vtest_main PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
vcc_tool(vtest HOST_LIBS OBJECTS vtest_main virtest_files lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ} ${LD_LIB} ld_files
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
# pp-cxx-token-test: the preprocessor's C++ token call (the test pp-cxx-token)
vcc_objects(pp_cxx_token_test_main SOURCES test/pp/cxx-token-test.cpp)
vcc_tool(pp-cxx-token-test HOST_LIBS OBJECTS pp_cxx_token_test_main lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# lex-tokens-release-test: the lexer's tokens given back and lexed again (the test lex-tokens-release)
vcc_objects(lex_tokens_release_test_main SOURCES test/lex/tokens-release-test.cpp)
vcc_tool(lex-tokens-release-test HOST_LIBS OBJECTS lex_tokens_release_test_main lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# command-lines-test: the driver on command lines that gave a wrong result without a message
vcc_objects(command_lines_test_main SOURCES test/driver/command-lines-test.cpp)
vcc_tool(command-lines-test HOST_LIBS OBJECTS command_lines_test_main lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ}
  LINK_FLAGS ${vcc_ldflags} ${pthread_flag})
# sema2-model-test: sema2's storage checks that only a failing program reaches
vcc_objects(sema2_model_test_main SOURCES test/cxx/sema2-model-test.cpp FLAGS -fno-rtti)
vcc_tool(sema2-model-test HOST_LIBS OBJECTS sema2_model_test_main lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ}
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
# vcc: every tool, the default target
