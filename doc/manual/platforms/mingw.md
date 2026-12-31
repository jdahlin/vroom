# Windows with MinGW

[MinGW-w64](https://www.mingw-w64.org) has free headers and libraries for Windows, so you can make Windows programs without Visual Studio. vroom compiles C for it and links the program. For C++ you get an error, and this target has had little testing.

The target is `x86_64-w64-mingw32`. There's no support for MinGW on arm64.

## Compile and link

On Debian and Ubuntu, install MinGW's GCC, and Wine to run the program:

```sh
sudo apt install gcc-mingw-w64-x86-64 wine
```

```console
$ vcc --target=x86_64-w64-mingw32 hello.c -o hello.exe
$ wine hello.exe
Hello, long is 32 bits
```

Use `vcc`, which is `v++` for C. `v++` treats a `.c` file as C++, and gives an error for this target.

Add `-shared` to make a DLL, or `-static` to need no DLL from MinGW.

## Programs without a console

`-mwindows` makes a program that opens no console, and links the libraries for windows and dialogs:

```sh
vcc --target=x86_64-w64-mingw32 main.c -mwindows -o main.exe
```

`-municode` starts the program at `wmain`. [Windows programs](../options/windows-programs.md) explains both.

## What you need installed

| Part | Comes from |
| --- | --- |
| C and Windows headers, `crt2.o`, `libmsvcrt` | MinGW-w64 |
| `crtbegin.o`, `libgcc` | MinGW's GCC |
| headers such as `<stddef.h>` | clang or GCC |
| the linker | vroom |

`v++` looks in `/usr/x86_64-w64-mingw32` and `/usr/lib/gcc/x86_64-w64-mingw32`. For MinGW in another directory, use [`--sysroot`](../options/sysroot.md).

LLVM-MinGW, which has clang's libraries instead of GCC's, compiles but doesn't link: `v++` doesn't find its runtime library.

## Limits

- [C++ isn't supported](https://github.com/jdahlin/vroom/issues/2084). For C++ on Windows, use [Microsoft's ABI](windows.md).
- `<stdbit.h>` [is missing](https://github.com/jdahlin/vroom/issues/2085).
- [`-flto`](../options/link-time-optimization.md) gives a warning and has no effect.
