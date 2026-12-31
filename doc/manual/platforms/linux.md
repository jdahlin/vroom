# Linux

On Linux, `v++` makes programs, static programs, and shared libraries, for x86-64 and arm64. It works with glibc and with musl.

```console
$ v++ hello.cpp -o hello
$ ./hello
Hello from 64-bit long
```

| Target | System |
| --- | --- |
| `x86_64-linux-gnu` | x86-64 with glibc |
| `aarch64-linux-gnu` | arm64 with glibc |
| `x86_64-linux-musl` | x86-64 with musl |
| `aarch64-linux-musl` | arm64 with musl |

Without `--target`, you get the system you're on. For C, use `vcc` in place of `v++`, and the program doesn't need the C++ library.

## What you need installed

Install your distribution's C++ compiler package, such as `g++` on Debian and Ubuntu. You won't run that compiler, but several files that every program needs come with it:

| Part | Comes from |
| --- | --- |
| C headers and library, `crt1.o` | glibc or musl |
| C++ headers and library | GCC's `libstdc++`, or `libc++` with [`-stdlib=libc++`](../options/cxx-library.md) |
| `crtbegin.o`, `libgcc` | GCC |
| headers such as `<stddef.h>` and `<immintrin.h>` | clang or GCC |
| the linker | vroom |

`v++` looks for GCC in `/usr/lib/gcc` and takes the newest version. [`--gcc-install-dir`](../options/gcc-toolchain.md) chooses another.

## Compile for arm64 on x86-64

On Debian and Ubuntu, one package has the headers and libraries for arm64. With QEMU, you can also run the result:

```sh
sudo apt install g++-aarch64-linux-gnu qemu-user
v++ --target=aarch64-linux-gnu hello.cpp -o hello-arm64
qemu-aarch64 -L /usr/aarch64-linux-gnu ./hello-arm64
```

`-L` tells QEMU where the arm64 libraries are. A program made with [`-static`](../options/static.md) doesn't need it.

If you see `'bits/c++config.h' file not found`, only the C part is installed.

In the other direction, from arm64 to x86-64, the package is `g++-x86-64-linux-gnu`.

## Use the files of another system

[`--sysroot`](../options/sysroot.md) names a directory with a copy of another Linux system. This one gets Alpine, which uses musl, from its container image:

```sh
docker run --name alpine-cxx alpine apk add g++
mkdir alpine
docker export alpine-cxx | tar -x -C alpine
v++ --target=x86_64-linux-musl --sysroot=alpine -static hello.cpp -o hello
```

A static program with musl has everything in one file and runs on any Linux system with the same processor.

With Alpine 3.25, the last command fails with `relocation at 0xe2 is past the end of section 7`. Alpine compresses the debug information in its startup files, and vroom's linker can't read that yet. Decompress it first:

```sh
find alpine/usr/lib \( -name '*.o' -o -name '*.a' \) -exec objcopy --decompress-debug-sections {} \;
```

## Options only for Linux

| Option | Effect |
| --- | --- |
| [`-flto`](../options/link-time-optimization.md) | optimizes across source files when you link |
| [`-static`](../options/static.md) | puts every library in the program |
| [`--gcc-install-dir`, `--gcc-toolchain`](../options/gcc-toolchain.md) | choose a GCC installation |
| [`-mno-red-zone`, `-mcmodel=kernel`](../options/red-zone.md) | for kernels |

## Limits

- `-static-pie` gives an error.
- Compressed debug information in an object file gives an error when you link.
- On arm64, the generated code isn't as well tuned: some [optimization passes](../passes.md) run only for x86-64.
- Android isn't supported.
