# The assembler and the linker

You rarely need to run these yourself, because `v++` assembles and links on its own. Use them when your build system calls an assembler or a linker directly. Both list their options with `--help`.

## Assemble a file

`vasm` turns an assembly file into an object file:

```sh
vasm --target=x86_64-linux-gnu foo.s -o foo.o
```

Always give `--target`. Without it, `vasm` assembles for arm64 Linux, whatever computer you're on.

## Combine object files

`vlink` is the linker. It writes ELF, PE/COFF, Mach-O, and WebAssembly files, and takes the options you'd give the usual linker for each: those of GNU `ld` for ELF, and those of `wasm-ld` for WebAssembly.

```sh
vlink -r a.o b.o -o both.o
```

To link a whole program, use `v++` instead. A program also needs the system's startup files and libraries, and `v++` knows where to find those.
