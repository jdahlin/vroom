# ld: the linker

`vlink`, plus `vobjcopy` and `vnm`. `ld.cpp` includes its parts as one translation unit (internal header `internal.cppm`); the driver also links it in and calls it per link. Per-CPU relocations are in `../arch/<cpu>/ld/`, Mach-O, PE and WebAssembly linking in `../platform/`.
Tests: `vtest vlink-opts`, `vlink-dyn`, `vlink-bad`, `vlink-pe-bad`, `vlink-wasm`.
