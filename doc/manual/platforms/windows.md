# Windows

`v++` compiles for Windows with Microsoft's ABI, so you can link its object files with those from Visual Studio. It can't link a program by itself yet. You compile with `-c`, and then run `vlink` or Microsoft's `link.exe`, which take the same options.

| Target | Processor |
| --- | --- |
| `x86_64-pc-windows-msvc` | x86-64 |
| `aarch64-pc-windows-msvc` | arm64 |

If you want GCC's libraries instead of Microsoft's, see [MinGW](mingw.md).

## Compile and link

On Windows, do this in a developer command prompt, which sets the variables `INCLUDE` and `LIB`:

```bat
vcc --target=x86_64-pc-windows-msvc -c hello.c -o hello.obj
vlink /nologo /subsystem:console hello.obj msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib /out:hello.exe
hello.exe
```

Use `vcc` for C and `v++` for C++. For C++ code that catches exceptions, keep `vccrt.lib` in the same directory as `vlink`, where the build puts it. It has the function that Windows calls to find a `catch`. If you link with `link.exe`, add the library to the command. On arm64 it's called `vccrt-arm64.lib`.

To put Microsoft's C library in the program instead of using its DLL, link with `libcmt.lib libvcruntime.lib libucrt.lib` in place of the first three libraries.

## Make a DLL

Mark what the DLL shows with `__declspec(dllexport)`:

```c
__declspec(dllexport) int add(int a, int b) { return a + b; }
```

```bat
vcc --target=x86_64-pc-windows-msvc -c add.c -o add.obj
vlink /nologo /dll /noentry add.obj /out:add.dll /implib:add.lib
```

A program that uses the DLL links `add.lib`. This DLL needs no C library, so `/noentry` leaves out the startup code.

## What you need installed

| Part | Comes from |
| --- | --- |
| C headers and library | the Windows SDK |
| C++ headers, `vcruntime.lib` | Visual Studio or its build tools |
| headers such as `<stddef.h>` and `<immintrin.h>` | clang or GCC |
| exception handling, `vccrt.lib` | vroom |
| the linker | `vlink`, or Visual Studio's `link.exe` |

`v++` uses `INCLUDE` and `LIB` if they're set. If they aren't, it asks the registry, and takes the newest Visual Studio and SDK that are complete.

## Compile for Windows on Linux

Copy Visual Studio's `VC` directory and the directory `Windows Kits` into one directory, and name it with `--sysroot`:

```sh
vcc --target=x86_64-pc-windows-msvc --sysroot=/opt/msvc -c hello.c -o hello.obj
```

`vlink` doesn't know about `--sysroot`. Give it the three library directories, with your own version numbers:

```sh
VC="/opt/msvc/VC/Tools/MSVC/14.52.37025/lib/x64"
SDK="/opt/msvc/Windows Kits/10/Lib/10.0.26100.0"
vlink /nologo /subsystem:console hello.obj "/libpath:$VC" "/libpath:$SDK/ucrt/x64" "/libpath:$SDK/um/x64" \
  msvcrt.lib vcruntime.lib ucrt.lib kernel32.lib /out:hello.exe
```

[Wine](https://www.winehq.org) can run the program:

```console
$ wine hello.exe
Hello, long is 32 bits
```

## C++ headers

Many headers of Microsoft's C++ library don't compile yet. `<vector>`, `<string>`, `<memory>`, `<algorithm>`, and `<iostream>` are among those that give errors. `<cstdio>` and `<cstdint>` work, and so do `<windows.h>` and the C headers.

vroom's own tests on Windows use the headers of LLVM's `libc++` instead.

## Limits

- Without `-c`, you get the message `no Visual Studio with a C++ compiler was found`, [even if you have one](https://github.com/jdahlin/vroom/issues/2199).
- Pointers to members of a class with a virtual base [give an error](https://github.com/jdahlin/vroom/issues/2082).
- `__vectorcall` and `#pragma comment(lib, ...)` are ignored without a warning. Name the libraries in the link command.
- On arm64, a function [larger than 1 MB](https://github.com/jdahlin/vroom/issues/2114) gives an error.
- [`-flto`](../options/link-time-optimization.md) gives a warning and has no effect.

The [issues for Windows](https://github.com/jdahlin/vroom/issues?q=is%3Aopen+label%3A%22area%3A+Windows%22) have the rest.
