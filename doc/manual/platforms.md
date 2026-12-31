# Platforms

vroom is furthest along on x86-64 Linux, where large programs such as Chromium and PostgreSQL build. This table says what you can expect elsewhere. Each system has a page on how to compile and link for it.

| System | C | C++ | Who links |
| --- | --- | --- | --- |
| [Linux on x86-64 and arm64](platforms/linux.md) | yes | yes | `v++` |
| [macOS on arm64](platforms/macos.md) | yes | yes | `v++` |
| [Windows on x86-64 and arm64](platforms/windows.md) | yes | yes | `vlink`, or Microsoft's `link.exe` |
| [Windows with MinGW, x86-64](platforms/mingw.md) | yes | no | `v++` |
| [WebAssembly, 32-bit and 64-bit](platforms/webassembly.md) | yes | yes | `v++`, or Emscripten with `vlink` |

[Processors](processors.md) says which instructions `v++` uses on each kind of processor. There's no support for macOS on Intel, 32-bit x86, 32-bit Arm, or RISC-V.

## Compile for another system

One `v++` compiles for all of them, and so does `vcc`, which is the same compiler for C. Name the system with [`--target`](options/target.md):

```sh
v++ --target=aarch64-linux-gnu -c square.cpp
```

That's enough for code that includes no headers. For anything else, `v++` needs the other system's headers, and to make a program it also needs its libraries. vroom doesn't come with either. The page for each system says where to get them.

If `v++` can't find something, add [`-v`](options/show-steps.md) to see which directories it uses.

## What differs in your code

The same C or C++ type can have another size on another system:

| System | `long` | `long double` | `wchar_t` | `void *` | `char` |
| --- | --- | --- | --- | --- | --- |
| Linux, x86-64 | 8 bytes | 16 bytes | 4 bytes | 8 bytes | signed |
| Linux, arm64 | 8 bytes | 16 bytes | 4 bytes | 8 bytes | unsigned |
| macOS | 8 bytes | 8 bytes | 4 bytes | 8 bytes | signed |
| Windows | 4 bytes | 8 bytes | 2 bytes | 8 bytes | signed |
| Windows with MinGW | 4 bytes | 16 bytes | 2 bytes | 8 bytes | signed |
| WebAssembly, 32-bit | 4 bytes | 16 bytes | 4 bytes | 4 bytes | signed |
| WebAssembly, 64-bit | 8 bytes | 16 bytes | 4 bytes | 8 bytes | signed |

Use types such as `int64_t` and `size_t` where the size matters. [`-fsigned-char`](options/signed-char.md) makes plain `char` signed everywhere.

## Where vroom itself runs

You can build vroom on Linux with glibc or musl, on a Mac with Apple silicon, and on Windows for x86-64. [Build vroom](development/building.md) says how.
