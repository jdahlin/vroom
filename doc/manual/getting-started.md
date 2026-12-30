# Getting started

This page takes you from a fresh checkout to a program compiled with vroom. There are no downloads yet, so you build the toolchain yourself first.

You need Linux or an arm64 Mac to follow along. vroom works on Windows too, but there you link with Microsoft's linker, and [Building and testing](../BUILDING.md) is the better place to start.

## Build vroom

Install CMake 3.28 or later, Ninja, Python 3, and a compiler that knows C++23, such as clang 23. Then get the source and build it:

```sh
git clone https://github.com/jdahlin/vroom
cd vroom/src
cmake --preset vcc
cmake --build --preset vcc
cd ..
```

The tools end up in `build/linux/src`, or in `build/src` on a Mac. Add that directory to your path:

```sh
export PATH="$PWD/build/linux/src:$PATH"
```

To check that your shell finds the compiler, run `v++ --version`.

## Compile a program

The compiler is called `v++`, and you use it the way you'd use `clang++`. Save this as `hello.cpp`:

```cpp
#include <iostream>

int main() {
  std::cout << "Hello from vroom\n";
}
```

Compile it and run it:

```sh
v++ -O2 hello.cpp -o hello
./hello
```

`v++` compiles, assembles, and links in one go. It uses the C++ standard library that's already on your system.

If your program is in C, add `-x c`:

```sh
v++ -x c hello.c -o hello
```

Without it, `v++` reads a `.c` file as C++, as `clang++` does, and rejects C code that isn't valid C++.

## Use it in your own project

Most build systems let you choose the compiler. With CMake, name `v++` when you configure a new build directory:

```sh
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=v++
cmake --build build
```

vroom isn't released yet, and a large project may well run into something that's missing. Usually you get an error that says what `v++` can't do. A few options are accepted and then do nothing, so if you depend on a particular one, look it up in [How far options are supported](option-support.md).

On arm64 Linux you can't link shared libraries yet. Compile with `-c` there, and link the objects with another linker.

If a program builds but gives the wrong answer, please report it. [Known problems and reporting bugs](problems.md) says what to include.
