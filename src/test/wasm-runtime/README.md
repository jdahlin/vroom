# The wasm test runtime's own tests (`vtest wasm-runtime`)

Each program is here twice more as an object, `NAME.wasm32.o` and `NAME.wasm64.o`, compiled once by clang 23
(the reference compiler): the suite links them against the emscripten sysroot with vtest's link line, runs
every module of a width in one process of `src/test/rt/wasm-run.mjs` and compares status, exit code and
output with the table in `src/bin/vtest/suite-wasm-runtime.cpp`.  It tests the sysroot, the link line and
the launcher without vcc's WebAssembly code generator, and it is what that code generator's objects have to
link and run like (doc/PLAN-wasm.md W3).

The objects were made in this directory, `W` 32 and 64, `SYSROOT` work/emscripten/emscripten/cache/sysroot:

    F="--target=wasm$W-unknown-emscripten -O1 -fwasm-exceptions -mllvm -wasm-enable-sjlj -fno-ident -nostdinc -c"
    clang   $F -I ../rt/include -isystem ../../headers/freestanding NAME.c            (basics longjmp trap hang recursion)
    clang++ $F -fexceptions NAME.cpp                                                  (exceptions uncaught)
    clang   $F -pthread -isystem ../../headers/freestanding -isystem $SYSROOT/include threads.c
    clang++ $F -pthread -fexceptions -isystem ../../headers/freestanding -isystem $SYSROOT/include thread-exceptions.cpp

A changed source needs its two objects made again.

The suite also compiles the programs with threads itself, with `v++` at `-O0` and `-O2`; `std-thread.cpp`
(libc++'s `<thread>`) has no object of clang's.
