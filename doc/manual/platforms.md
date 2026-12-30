# Platforms

vroom is furthest along on x86-64 Linux, where large programs such as Chromium and PostgreSQL build. This page says what you can expect elsewhere. You can compile for any of these systems on any other, with [`--target`](options/target.md).

| System | C | C++ | Who links |
| --- | --- | --- | --- |
| [Linux on x86-64](#linux) | yes | yes | `v++` |
| [Linux on arm64](#linux) | yes | yes | `v++` |
| [macOS on arm64](#macos) | yes | yes | `v++` |
| [Windows on x86-64 and arm64](#windows) | yes | yes | `vlink`, or Microsoft's `link.exe` |
| [Windows with MinGW, x86-64](#mingw) | yes | no | `v++` |
| [WebAssembly, 32-bit and 64-bit](#webassembly) | yes | yes | Emscripten, with `vlink` |

There's no support for macOS on Intel, 32-bit x86, 32-bit Arm, or RISC-V.

## Linux

`v++` makes programs, static programs, and shared libraries. It works with glibc and with musl. The C library, its headers, and the C++ library come from your system, so install a compiler package such as `g++` even though you won't run it.

[Link-time optimization](options/link-time-optimization.md) works only on Linux.

On arm64, `v++` compiles and links the same things as on x86-64. The generated code isn't as well tuned there: some [optimization passes](passes.md) run only for x86-64.

## macOS

On a Mac with Apple silicon, `v++` makes programs, dynamic libraries, and bundles. It needs Apple's SDK, which comes with Xcode or its command-line tools. You can debug the result with `lldb`, and `dsymutil` reads its debug information.

Two linker options are missing. `-r`, which combines object files into one, doesn't work, and `-dead_strip` is accepted but removes nothing.

## Windows

`v++` compiles for Microsoft's ABI, so its object files can be linked with those from Visual Studio. It can't link a program yet. Compile with `-c`, and give the objects to `vlink` or to Microsoft's `link.exe`, which take the same options:

```sh
v++ --target=x86_64-pc-windows-msvc -c hello.c -o hello.obj
vlink /nologo /subsystem:console hello.obj msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib /out:hello.exe
```

You need the Windows SDK and Visual Studio's libraries. Without `-c`, the message says that no Visual Studio was found, even if you have one.

`<windows.h>` compiles, but some headers of Microsoft's C++ library don't, `<vector>` and `<string>` among them. Use libc++'s headers instead.

These things are missing or go wrong:

- pointers to members of a class with a virtual base give an error
- `__vectorcall` and `#pragma comment(lib, ...)` are ignored
- a single function can't be larger than 1 MB on arm64

The [issues for Windows](https://github.com/jdahlin/vroom/issues?q=is%3Aopen+label%3A%22area%3A+Windows%22) have the rest.

## MinGW

With `--target=x86_64-w64-mingw32`, `v++` compiles C and links it with MinGW's libraries. For C++ you get an error. This target has had little testing.

## WebAssembly

Use vroom with [Emscripten](https://emscripten.org): it brings the C and C++ libraries, and runs `v++` where it would run clang, and `vlink` in place of `wasm-ld`. Programs with threads, exceptions, and iostreams work, both as wasm32 and as wasm64.

C++ exceptions need `-fwasm-exceptions`. The older kind, which goes through JavaScript, gives an error.

With `-msimd128`, `v++` uses WebAssembly's vector instructions. You can call them through `<wasm_simd128.h>`, and loops use them on their own.

You can also do without Emscripten if your code needs no C library:

```sh
v++ --target=wasm32-unknown-unknown -nostdlib -Wl,--no-entry -Wl,--export=add add.cpp -o add.wasm
```

## Where vroom itself runs

You can build vroom on Linux with glibc or musl, on a Mac with Apple silicon, and on Windows for x86-64. [Building and testing](../BUILDING.md) says how.
