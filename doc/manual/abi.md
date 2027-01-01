# Binary compatibility

Object files from different compilers work together when they agree on how to call functions, lay out data, and name symbols. That agreement is called an ABI. This page says which one `v++` follows on each system, and what it looks like.

| System | C | C++ |
| --- | --- | --- |
| Linux, x86-64 | System V | Itanium |
| Linux, arm64 | Arm's AAPCS64 | Itanium |
| macOS | AAPCS64, with Apple's changes | Itanium |
| Windows, x86-64 and arm64 | Microsoft's | Microsoft's |
| Windows with MinGW | Microsoft's for x64 | not available yet |
| WebAssembly | WebAssembly's C ABI | Itanium |

These are the ones that GCC and clang use on the same system. You can compile one file with `v++`, another with clang, and link them.

The name Itanium comes from the processor that the C++ rules were first written for. Almost every system except Windows uses them now.

## A call

A call saves the address to return to, and the function removes everything that it added before it returns:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/normal-call.svg"
</figure>

## Arguments

The first arguments go in registers. On x86-64 Linux, integers and floating-point numbers have registers of their own:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/argument-passing.svg"
</figure>

Other systems pass the same call differently:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/argument-passing-targets.svg"
</figure>

| System | Integers | Floating point | Structures in registers | Larger structures |
| --- | --- | --- | --- | --- |
| Linux, x86-64 | 6 registers | 8 registers | up to 16 bytes | copied to the stack |
| Linux and macOS, arm64 | 8 registers | 8 registers | up to 16 bytes, or 4 numbers of the same floating-point type | address of a copy |
| Windows, x86-64 | 4 registers, counted together with floating point | 4 registers | 1, 2, 4, or 8 bytes | address of a copy |

A function with `...`, such as `printf`, has rules of its own on some systems:

* On x86-64 Linux, `al` says how many floating-point registers are used.
* On macOS, everything after the named arguments goes on the stack.
* On Windows for arm64, floating-point numbers go in the integer registers.
* On WebAssembly, the caller stores them in memory, and passes the address.

That's why a program has to declare `printf` before it calls it.

## Return values

A small structure comes back in registers, and a large one in memory that the caller provides:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/return-values.svg"
</figure>

A C++ object with a copy constructor or destructor of its own goes through memory, whatever its size. The caller makes the copy, and passes its address.

## The stack

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/stack-frame.svg"
</figure>

The stack pointer is a multiple of 16 at each call. [`-mno-red-zone`](options/red-zone.md) turns off the use of the red zone.

## Names

C++ allows several functions with the same name, so the symbol has to include the types of the parameters:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/name-mangling.svg"
</figure>

| Function | Linux and WebAssembly | macOS | Windows |
| --- | --- | --- | --- |
| `foo::bar(int, const char *)` | `_ZN3foo3barEiPKc` | `__ZN3foo3barEiPKc` | `?bar@foo@@YAXHPEBD@Z` |
| `int foo::max<int>(int, int)` | `_ZN3foo3maxIiEET_S1_S1_` | `__ZN3foo3maxIiEET_S1_S1_` | `??$max@H@foo@@YAHHH@Z` |

`c++filt` turns the first two kinds back into C++. `extern "C"` turns this off for functions that C code calls.

## Virtual functions

An object with virtual functions starts with a pointer to a table for its class:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/virtual-call.svg"
</figure>

With two base classes, there's one table pointer for each:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/multiple-inheritance.svg"
</figure>

If you add a virtual function to a class, or change their order, compile everything that uses the class again. Code compiled earlier still uses the old places in the table.

## Exceptions

A `try` costs nothing until something is thrown. The compiler writes tables that say what to do at each call, and the C++ library reads them:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/exceptions.svg"
</figure>

The diagram shows Linux and macOS. Windows has tables in Microsoft's format. WebAssembly has instructions for exceptions, and needs `-fwasm-exceptions`.

An exception can pass through code from GCC, clang, and `v++` in the same program.

## What can still go wrong

Two files can disagree even with the same ABI, if the options differ:

* `-fshort-enums`, `-fpack-struct`, and other options for [type layout](options/type-layout.md) change the size of types.
* `-mavx` changes how [vectors](extensions/vectors.md) of 32 bytes are passed. `v++` warns about it with [`-Wpsabi`](warnings.md).
* `_Atomic` structures in a function with [Microsoft's calling convention](extensions/attributes.md) are passed as the same structure without `_Atomic`, as GCC does. clang splits them into their members, so such a function can't be called between the two.
* The C++ library has to be the same. libc++ and libstdc++ have different classes for `std::string`.
* `_GLIBCXX_USE_CXX11_ABI` and `_GLIBCXX_DEBUG` change the types in libstdc++.
