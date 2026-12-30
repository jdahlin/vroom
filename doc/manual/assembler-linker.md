# The assembler and the linker

`v++` assembles and links by itself, so most builds never call these two. They are there for build systems that run an assembler or a linker of their own. `--help` lists the options of each.

## vasm

`vasm` assembles one file into an object:

```sh
vasm --target=x86_64-linux-gnu foo.s -o foo.o
```

Without `--target=` it assembles for arm64 Linux, on every host.

## vlink

`vlink` links ELF, PE/COFF, Mach-O and WebAssembly. It takes the options of the linker that is usual for each format: GNU ld's for ELF, and `wasm-ld`'s for WebAssembly.

```sh
vlink -r a.o b.o -o both.o
```

To link a program, let `v++` do it: it knows the start files and libraries that the system needs.
