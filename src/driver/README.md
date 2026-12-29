# driver: compile jobs

One compile job from a clang command line: `job.cpp` calls the pieces (`cmdline.cpp`, `searchpath.cpp`, `predef.cpp`, `depfile.cpp`, `output.cpp`, the link steps).

There is a link step for x86-64 Linux (`link-linux.cpp`), arm64 macOS (`link-darwin.cpp`), WebAssembly (`link-wasm.cpp`) and MinGW (`link-mingw.cpp`) only; each runs the `vlink` beside `v++`.

An option vcc has no row for (`cmdline.cpp`) is looked up in `include/driver/clang-options.h`, the names clang's driver takes: one of those is ignored, or a warning where that changes what the user gets (`unimplemented-options.cpp`), any other is an error in clang's words.  An unknown `-W` is a warning (`warning-groups.cpp`), an error under `-Werror`.

Objective-C++ (`-x objective-c++`, `.mm`, `.mii`) is C++ with clang's Objective-C macros (`predef.cpp`) and, with `-fblocks`, blocks, the types `id`, `Class` and `SEL`, and `@interface NAME @end`, a class without members ([ext:clang_objective_c]); anything else written with `@` is an error, and so is Objective-C.
