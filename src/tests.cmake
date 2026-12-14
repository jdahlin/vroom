# The tests: `ctest --preset vcc` (or x86, vtest, vir) in src/; the only entry point.
# One list, so there is one answer to "what do I run".  A test is one of bench/'s
# harnesses with its arguments; the tools are built first (`cmake --build --preset vcc`).
# Labels: x86 (needs an x86-64 Linux host), vtest (runs its programs through
# vtest: one build process, one run process; AGENTS.md
# "Running tests").  CI's x86 job is `ctest -L x86`.  New harnesses are added here.
enable_testing()
set(BENCH "${SRC}/../bench")
cmake_host_system_information(RESULT vcc_cores QUERY NUMBER_OF_LOGICAL_CORES)
set(JOBS ${vcc_cores} CACHE STRING "parallel jobs of the harnesses that take -j (pass -DJOBS=6 on a shared machine)")

function(vcc_test name labels)
  add_test(NAME ${name} COMMAND ${ARGN} WORKING_DIRECTORY "${SRC}/..")
  set_tests_properties(${name} PROPERTIES LABELS "${labels}" TIMEOUT 1800 ENVIRONMENT "VCC_BIN=${OUT}")
  if("${labels}" MATCHES "vtest")
    set_tests_properties(${name} PROPERTIES RESOURCE_LOCK vtest-directory) # (they share one output directory)
  endif()
endfunction()

# A suite of `vtest suite NAME`: collected, built, run and judged by one tool, no Python, no other
# compiler; its expectations are the files next to the tests (doc/PLAN-tests.md).
function(vtest_suite name labels)
  add_test(NAME ${name} COMMAND ${OUT}/vtest suite ${ARGN} -j ${JOBS} --junit ${OUT}/vtest-out/${name}.junit.xml
           WORKING_DIRECTORY "${SRC}/..")
  set_tests_properties(${name} PROPERTIES LABELS "${labels}" TIMEOUT 1800)
endfunction()

if(vtest_dep)
  foreach(level 0 1 2 3)
    vtest_suite(vcc-O${level} "x86;vtest;fast" vcc -O ${level} -d ${OUT}/vtest-out/vcc-O${level})
    # the C++ front end's programs (src/test/cxx/run), expectations next to them; VCC_VMREG_CHECK: regions
    # handed back to the pool are filled with 0xa5 (the compiles share one process, as vccd's do)
    vtest_suite(cxx-run-O${level} "x86;vtest" cxx-run -O ${level} -d ${OUT}/vtest-out/cxx-run-O${level})
    set_tests_properties(cxx-run-O${level} PROPERTIES ENVIRONMENT "VCC_VMREG_CHECK=1")
  endforeach()
  # the source checks (vtest check, doc/PLAN-tests.md T7): one process each, no Python
  foreach(check std-headers type-names cxx-nullptr cxx-layering cxx-spec-anchors host-portability)
    add_test(NAME check-${check} COMMAND ${OUT}/vtest check ${check} --check WORKING_DIRECTORY "${SRC}/..")
    set_tests_properties(check-${check} PROPERTIES LABELS "x86;check;fast" TIMEOUT 120)
  endforeach()
  # against work/spec: registered where it exists (a collection-time requirement, not a skip at run time);
  # the selftest has a spec of its own
  if(EXISTS "${SRC}/../work/spec/cxx-spec/README.md")
    add_test(NAME check-spec-refs COMMAND ${OUT}/vtest check spec-refs WORKING_DIRECTORY "${SRC}/..")
    set_tests_properties(check-spec-refs PROPERTIES LABELS "x86;check;fast" TIMEOUT 120)
    add_test(NAME check-gen-diagids COMMAND ${OUT}/vtest check gen-diagids WORKING_DIRECTORY "${SRC}/..")
    set_tests_properties(check-gen-diagids PROPERTIES LABELS "x86;check;fast" TIMEOUT 60)
    add_test(NAME gen-syntax-views COMMAND ${OUT}/vtest gen syntax-views --check WORKING_DIRECTORY "${SRC}/..")
    set_tests_properties(gen-syntax-views PROPERTIES LABELS "x86;check;fast" TIMEOUT 120)
  endif()
  add_test(NAME check-spec-refs-selftest COMMAND ${CMAKE_COMMAND} -E env --unset=VCC_SPEC ${OUT}/vtest check spec-refs --selftest WORKING_DIRECTORY "${SRC}/..")
  set_tests_properties(check-spec-refs-selftest PROPERTIES LABELS "x86;check;fast" TIMEOUT 60)
  add_test(NAME check-gen-parse-examples-selftest COMMAND ${CMAKE_COMMAND} -E env --unset=VCC_SPEC ${OUT}/vtest gen parse-examples --selftest WORKING_DIRECTORY "${SRC}/..")
  set_tests_properties(check-gen-parse-examples-selftest PROPERTIES LABELS "x86;check;fast" TIMEOUT 60)
  add_test(NAME process-test COMMAND ${OUT}/process-test WORKING_DIRECTORY "${SRC}/..")
  set_tests_properties(process-test PROPERTIES LABELS "x86;check;fast" TIMEOUT 60)
  add_test(NAME check-selftest COMMAND ${OUT}/vtest check all --selftest WORKING_DIRECTORY "${SRC}/..")
  set_tests_properties(check-selftest PROPERTIES LABELS "x86;check;fast" TIMEOUT 120)
  vcc_test(vtest "x86;vtest" python3 ${BENCH}/vtest-test.py --bin-dir ${OUT})
  # the C suites, natively, no clang: VIR's verifier and allocation check on, as CI ran them
  foreach(suite vcc gcc tcc inline alias)
    foreach(level 0 1 2 3)
      vtest_suite(${suite}-verify-O${level} "x86;vtest" ${suite} -O ${level} --vflags "-fvir-verify -fvir-check -fvir-passes=verify"
                  -d ${OUT}/vtest-out/${suite}-verify-O${level})
    endforeach()
  endforeach()
  vtest_suite(diag "x86;vtest;fast" diag -d ${OUT}/vtest-out/diag)
  vtest_suite(field-uses "x86;vtest;fast" field-uses -d ${OUT}/vtest-out/field-uses)
  vtest_suite(cxx-include-guard "x86;vtest;fast" cxx-include-guard -d ${OUT}/vtest-out/cxx-include-guard)
  vtest_suite(vas-obj "x86;vtest;fast" vas-obj -d ${OUT}/vtest-out/vas-obj)
  vtest_suite(cxx-depfile "x86;vtest;fast" cxx-depfile -d ${OUT}/vtest-out/cxx-depfile)
  vtest_suite(bitint "x86;vtest;fast" bitint -d ${OUT}/vtest-out/bitint)
  vtest_suite(contracts "x86;vtest;fast" contracts -d ${OUT}/vtest-out/contracts)
  # vpp -c = the object of vpp -S's text (was vcc-x86.py --objcmp's second half)
  vtest_suite(x86-objects-O0 "x86;vtest" x86-objects -O 0)
  vtest_suite(x86-objects-O2 "x86;vtest" x86-objects -O 2)
  # GCC's own suites, from the fetched work/testsuites/gcc (bench/fetch-testsuites.sh gcc), at -O0 as before
  set(gcc_testsuite "${SRC}/../work/testsuites/gcc")
  if(DEFINED ENV{VROOM_WORK})
    set(gcc_testsuite "$ENV{VROOM_WORK}/testsuites/gcc")
  endif()
  if(EXISTS "${gcc_testsuite}")
    vtest_suite(gcc-dg-O0 "x86;vtest" gcc-dg -O 0 -d ${OUT}/vtest-out/gcc-dg-O0)
    vtest_suite(gcc-execute-O0 "x86;vtest" gcc-execute -O 0 -d ${OUT}/vtest-out/gcc-execute-O0)
  endif()
  vtest_suite(atomic "x86;vtest;fast" atomic -d ${OUT}/vtest-out/atomic)
  vtest_suite(stress "x86;vtest" stress -d ${OUT}/vtest-out/stress)
  vtest_suite(vsh "x86;vtest;fast" vsh -d ${OUT}/vtest-out/vsh)
  vcc_test(host-dispatch "x86" python3 ${BENCH}/vcc-host-dispatch.py --bin-dir ${OUT})
  vcc_test(vlink-dyn "x86" python3 ${BENCH}/vlink-dyn.py)
  vcc_test(x86-intrinsics "x86" python3 ${BENCH}/vcc-x86intrinsics.py -j ${JOBS} -O 0 --bin-dir ${OUT})
  vcc_test(x86-eh "x86" python3 ${BENCH}/vcc-eh.py -j ${JOBS} --target x86_64)
  vcc_test(x86-eh-lsda "x86" python3 ${BENCH}/vcc-eh.py -j ${JOBS} --lsda --target x86_64)
  vcc_test(vir-run-check "x86" python3 ${BENCH}/vir-run-check.py -j ${JOBS} --bin-dir ${OUT})
endif()
if(vtest_dep)
  # VIR: units, shape tests, vectorizer, random mutants (no Python; doc/PLAN-tests.md T7)
  foreach(suite vir vir-shape vir-vectorize vir-mutate asm-shape vir-dump vir-dump-x86 tail-controls)
    vtest_suite(${suite} "vir;vtest;fast" ${suite} -d ${OUT}/vtest-out/${suite})
  endforeach()
endif()
# src/test/vir/compile-fail: uses of vir::emit that must not compile (doc/PLAN-vir-typed-build.md TB1): each
# compiles as it is and, with -DWRONG, fails with an error naming its `// EXPECT:` text; the host's C++ compiler
file(GLOB vir_compile_fail CONFIGURE_DEPENDS "${SRC}/test/vir/compile-fail/*.cpp")
foreach(source ${vir_compile_fail})
  get_filename_component(stem ${source} NAME_WE)
  file(STRINGS ${source} expect REGEX "^// EXPECT: " LIMIT_COUNT 1)
  string(REPLACE "// EXPECT: " "" expect "${expect}")
  set(compile ${CMAKE_CXX_COMPILER} -std=gnu++23 -fsyntax-only -I${SRC}/include -I${SRC}/include/host-posix ${source})
  add_test(NAME vir-compile-fail-${stem}-right COMMAND ${compile})
  add_test(NAME vir-compile-fail-${stem}-wrong COMMAND ${compile} -DWRONG)
  set_tests_properties(vir-compile-fail-${stem}-right PROPERTIES LABELS "vir;fast")
  set_tests_properties(vir-compile-fail-${stem}-wrong PROPERTIES LABELS "vir;fast" PASS_REGULAR_EXPRESSION "${expect}")
endforeach()
# Not here: harnesses that report known failures or need fetched suites (work/testsuites):
# vcc-ctests.py and the other
# arm64/qemu ones (CI's arm64 job); they are run by hand, see AGENTS.md.
include(unit-tests.cmake)
