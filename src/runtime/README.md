# runtime: libvccrt

For the MSVC targets the same sources make `vccrt.lib` (x64) and `vccrt-arm64.lib`, with the exception handler `seh-handler.c` and its `seh-pad*.S` (`cmake/runtime.cmake`).

vcc's run-time support library for `x86_64-w64-mingw32`: `__int128`, `__float128`, small-float and complex helpers, and the stack probe. Built by `build.sh`; rules in `runtime-internal.h`.
