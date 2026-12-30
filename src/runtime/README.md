# runtime: the run-time support library

What compiled code calls and no C library has, written from specifications: `__int128`, `__float128`,
small-float and complex helpers, and the processor's features (`__cpu_model`).  Rules in
`runtime-internal.h`.  The same sources make:

| Library | Target | Also has | Built by |
|---|---|---|---|
| `libvcc.a` | x86-64 and arm64 Linux | the unwinder, `__dso_handle` and the destructors at `dlclose` (`linux/`); on arm64 the atomic functions GCC and clang call (`outline-atomics-aarch64.S`).  An x86-64 build makes `libvcc-aarch64.a` too, with `v++` | `cmake/runtime.cmake` |
| `libvcc.a` | macOS arm64 | what libSystem lacks | `cmake/runtime.cmake` |
| `vccrt.lib`, `vccrt-arm64.lib` | x64 and arm64 Windows, MSVC's ABI | the exception handler, `seh-handler.c` and `seh-pad*.S` | `cmake/runtime.cmake` |
| `libvccrt.a` | x86-64 Windows, MinGW-w64 | the stack probe | `build.sh` |

On Linux everything is hidden: each program and shared object has its own copy.  The unwinder hands over to
`libgcc_s.so.1` where that is loaded and another image's frames want it (`linux/unwind.c`, "two unwinders").  Where `long double` is binary128 the
helpers follow the rounding mode and raise the exceptions (`VCCRT_FLOATING_ENVIRONMENT`).  Tests: `vtest
own-toolchain`, and `test/vccrt/differential.c`, whose results are in `test/vccrt/digests.h`; what is left
to do is in `doc/PLAN-own-toolchain.md`.
