# WebAssembly program or library: `-mexec-model`

A WebAssembly module can be a program that runs once, or a set of functions that a host calls when it likes. `-mexec-model=command` makes the first and is the default. `-mexec-model=reactor` makes the second.

A reactor has no `main`. The host calls `_initialize` once, which sets up global variables, and then the functions you export.

```sh
v++ --target=wasm32-wasip1 -mexec-model=reactor -c plugin.cpp
```
