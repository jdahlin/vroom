# driver: compile jobs

One compile job from a clang command line: `job.cpp` calls the pieces (`cmdline.cpp`, `searchpath.cpp`, `predef.cpp`, `depfile.cpp`, `output.cpp`, the link steps).

There is a link step for x86-64 Linux (`link-linux.cpp`), arm64 macOS (`link-darwin.cpp`), WebAssembly (`link-wasm.cpp`) and MinGW (`link-mingw.cpp`) only; each runs the `vlink` beside `v++`.
