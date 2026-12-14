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

if(vtest_dep)
  vcc_test(vtest "x86;vtest" python3 ${BENCH}/vtest-test.py --bin-dir ${OUT})
  vcc_test(x86-direct-objects "x86;vtest" python3 ${BENCH}/vcc-x86.py --suite vcc --objcmp -j ${JOBS})
  vcc_test(x86-vir-verify "x86;vtest" python3 ${BENCH}/vcc-x86.py --suite vcc -j ${JOBS} --vflags "-fvir-verify -fvir-check")
  vcc_test(x86-c-suites "x86;vtest" python3 ${BENCH}/vcc-x86.py -j ${JOBS})
  vcc_test(host-dispatch "x86" python3 ${BENCH}/vcc-host-dispatch.py --bin-dir ${OUT})
  vcc_test(vlink-dyn "x86" python3 ${BENCH}/vlink-dyn.py)
  vcc_test(x86-intrinsics "x86" python3 ${BENCH}/vcc-x86intrinsics.py -j ${JOBS} -O 0 --bin-dir ${OUT})
  # no vector or x87 register in code built with -mgeneral-regs-only (the x86 kernel's flags), at
  # the levels that differ: -O0 keeps block moves inline, -O2 is the default
  vcc_test(x86-no-simd-o0 "x86;vtest" python3 ${BENCH}/vcc-x86.py -j ${JOBS} -O 0 --fpcheck)
  vcc_test(x86-no-simd-o2 "x86;vtest" python3 ${BENCH}/vcc-x86.py -j ${JOBS} -O 2 --fpcheck)
  vcc_test(x86-intrinsics-o1 "x86" python3 ${BENCH}/vcc-x86intrinsics.py -j ${JOBS} -O 1 --bin-dir ${OUT})
  # C and C++ in, assembly checked, both targets, including the configurations a feature gate
  # leaves out (-mno-sse2): not run by any other test
  vcc_test(asm-shape "x86" python3 ${BENCH}/asm-shape.py --bin-dir ${OUT})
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
