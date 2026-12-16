# ld: the linker

`vlink`, plus `vobjcopy` and `vnm`. `ld.cpp` includes its parts as one translation unit (internal header `ld-internal.h`); the driver also links it in and calls it per link. Per-CPU relocations are in `../arch/<cpu>/ld/`, Mach-O and PE linking in `../platform/`.
Tests: `vtest suite vlink-opts`, `vlink-dyn`, `vlink-bad`, `vlink-pe-bad`.
