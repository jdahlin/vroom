# The tests: `ctest --preset vcc` (or x86, vtest, vir) in src/; the only entry point.
# One list, so there is one answer to "what do I run".  A test is one of bench/'s
# harnesses with its arguments; the tools are built first (`cmake --build --preset vcc`).
# Labels: x86 (needs an x86-64 Linux host), vtest (runs its programs through
# vtest: one build process, one run process; bench/vtestlib.py, AGENTS.md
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
  vcc_test(vtest "x86;vtest" python3 ${BENCH}/vtest-test.py --bin-dir ${OUT})
  vcc_test(x86-direct-objects "x86;vtest" python3 ${BENCH}/vcc-x86.py --suite vcc --objcmp -j ${JOBS})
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
  vtest_suite(pic "x86;vtest;fast" pic -d ${OUT}/vtest-out/pic)
  vtest_suite(bflayout "x86;vtest;fast" bflayout -d ${OUT}/vtest-out/bflayout)
  vtest_suite(ldconst "x86;vtest;fast" ldconst -d ${OUT}/vtest-out/ldconst)
  vtest_suite(c2y-cache "x86;vtest;fast" c2y-cache -d ${OUT}/vtest-out/c2y-cache)
  vtest_suite(c2y-cache-replay "x86;vtest;fast" c2y-cache -d ${OUT}/vtest-out/c2y-cache-replay) # (the caches choose their mode once per process)
  set_tests_properties(c2y-cache-replay PROPERTIES ENVIRONMENT "VCC_DR=1;VCC_DR_GAIN=0")
  vtest_suite(vlink-bad "x86;vtest;fast" vlink-bad -d ${OUT}/vtest-out/vlink-bad)
  vtest_suite(vlink-pe-bad "x86;vtest;fast" vlink-pe-bad -d ${OUT}/vtest-out/vlink-pe-bad)
  vtest_suite(embed-search "x86;vtest;fast" embed-search -d ${OUT}/vtest-out/embed-search)
  vtest_suite(cxx-prefix "x86;vtest;fast" cxx-prefix -d ${OUT}/vtest-out/cxx-prefix)
  vtest_suite(cfi "x86;vtest;fast" cfi -d ${OUT}/vtest-out/cfi)
  vtest_suite(dwarf "x86;vtest;fast" dwarf -d ${OUT}/vtest-out/dwarf)
  vtest_suite(debug-info "x86;vtest;fast" debug-info -d ${OUT}/vtest-out/debug-info)
  vtest_suite(debug-values "x86;vtest;fast" debug-values -d ${OUT}/vtest-out/debug-values)
  vtest_suite(debug-coverage "x86;vtest;fast" debug-coverage -d ${OUT}/vtest-out/debug-coverage)
  vtest_suite(cxx-debug-lines "x86;vtest;fast" cxx-debug-lines -d ${OUT}/vtest-out/cxx-debug-lines)
  vtest_suite(cxx-depfile "x86;vtest;fast" cxx-depfile -d ${OUT}/vtest-out/cxx-depfile)
  vcc_test(host-dispatch "x86" python3 ${BENCH}/vcc-host-dispatch.py --bin-dir ${OUT})
  vcc_test(vlink-dyn "x86" python3 ${BENCH}/vlink-dyn.py)
  vcc_test(x86-intrinsics "x86" python3 ${BENCH}/vcc-x86intrinsics.py -j ${JOBS} -O 0 --bin-dir ${OUT})
  vcc_test(x86-eh "x86" python3 ${BENCH}/vcc-eh.py -j ${JOBS} --target x86_64)
  vcc_test(x86-eh-lsda "x86" python3 ${BENCH}/vcc-eh.py -j ${JOBS} --lsda --target x86_64)
  vcc_test(vir-run-check "x86" python3 ${BENCH}/vir-run-check.py -j ${JOBS} --bin-dir ${OUT})
endif()
vcc_test(vir "vir" python3 ${BENCH}/vir-test.py -j ${JOBS})
vcc_test(vir-shape "vir" python3 ${BENCH}/vir-shape.py)
vcc_test(vir-vectorize "vir" python3 ${BENCH}/vir-vectorize.py)
# Not here: harnesses that report known failures or need fetched suites (work/testsuites):
# vcc-torture-execute.py, vcc-gcc-dg.py (vtest on x86-64), vcc-ctests.py and the other
# arm64/qemu ones (CI's arm64 job); they are run by hand, see AGENTS.md.
