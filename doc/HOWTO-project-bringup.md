# Bringing a real project up on vcc

Real projects are built through vcpkg, with `v++` as the compiler, and compared
with the same build by clang.  No per-project driver scripts: every step below
is a command or a few lines of vcpkg configuration.

## 1. Build vcc

```
cd src && cmake --preset vcc && cmake --build --preset vcc -j 8
```

`v++` is clang-compatible: `-c` compiles; an invocation with inputs and no
`-c`/`-S`/`-E` compiles its sources and links with vlink on clang's GNU
toolchain line (`driver/link-linux.cpp`; MinGW: `driver/link-mingw.cpp`).
Called as `clang++` or `v++` it adds the C++ library (`-nostdlib++` drops it).

## 2. Point vcpkg at v++ (done in packages/: triplets, toolchain, overlay ports, `ctest -L packages`)

Use a custom triplet that chain-loads a toolchain file setting the compilers:

```
# triplets/x64-linux-vcc.cmake
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_CMAKE_SYSTEM_NAME Linux)
set(VCPKG_CHAINLOAD_TOOLCHAIN_FILE ${CMAKE_CURRENT_LIST_DIR}/vcc-toolchain.cmake)

# triplets/vcc-toolchain.cmake
set(CMAKE_C_COMPILER   /path/to/build/linux/src/v++)
set(CMAKE_CXX_COMPILER /path/to/build/linux/src/v++)
```

Then `vcpkg install PORT --overlay-triplets=triplets --triplet=x64-linux-vcc`.
Build the same port with the stock triplet as the clang reference.  Ports that
use their own tests (`vcpkg install` with `--x-feature=tests`, or `ctest` in
the port's build tree) give a pass/fail comparison for free.

## 3. Replay one failing compile

vcpkg keeps each port's build tree under `buildtrees/PORT/`.  Take the failing
command from its `compile_commands.json` or from `ninja -t commands`, drop
`-MD`, `-MF` and `-o`, and run it with `-c SRC -o /dev/null` from the recorded
directory.  Do not keep a copy as a script.

## 4. Reduce

Read the line the error names (the first error hides the rest: fix it, run the
TU again).  Write a 10-line test with the same shape and check it with
`v++ -x c++ -std=c++20 -fsyntax-only` and against `clang++` (clang is the
reference).  A reduction goes in `src/test/cxx/` with the other tests of its
clause, not in the scratchpad.

## 5. Fix and verify

- Fix in the clause's file (`sema/CLAUSE/NAME.cpp`); cite `[label]/paragraph`.
- Targeted checks first: the reduction, then the clause's tests with
  `vtest suite NAME` and `vtest check all` before a PR.
- Rebuild the port to see that nothing that compiled broke.

## 6. Link and run

Undefined symbols at the link are emission bugs (inline static data members,
member functions of local or anonymous-namespace class templates, a function
marked undefined by a stale `last_declared`, ...): reduce the missing symbol
the same way (step 4), with `vnm` on the object to confirm what is and is not
defined.  Then run the port's tests against the clang build's results.

## 7. Benchmark

Compare `perf stat` (instructions) of the vcc build and the clang build of the
same port; keep runs short on the shared machine.
