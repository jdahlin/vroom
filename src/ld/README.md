# ld: the linker

`vlink`, plus `vobjcopy` and `vnm`. `ld.cpp` includes its parts as one translation unit (internal header `internal.cppm`); the driver also links it in and calls it per link. Per-CPU relocations are in `../arch/<cpu>/ld/`, Mach-O, PE and WebAssembly linking in `../platform/`.
`ld::link` is for a caller in the same process: it takes typed options (`include/ld/link-options.h`; `request.cpp` reads them, as `option-parse.cpp` does a command line), may have inputs in memory, is told which files were read and gets the messages one by one (`include/ld/link-host.h`; the library in `../vroom/` is one); `ld::ld_main` is the same without.
An ELF input is read in one form: compressed debug sections (`compressed-sections.cpp`, zlib) and CREL relocations (`compact-relocations.cpp`) are expanded in a copy of the object before anything else looks.
Tests: `vtest vlink-opts`, `vlink-dyn`, `vlink-bad`, `vlink-pe-bad`, `vlink-wasm`.
