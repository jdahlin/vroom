# Command-line options

`v++` takes the same options as clang. This page lists the ones most builds use, grouped by what you want to do. Options that link to a page of their own have an example there. For the complete list, run `v++ --help`.

Some options are accepted so that existing builds keep working, but don't do everything they do in clang. [How far options are supported](option-support.md) has the details.

## Choose what to produce

Without any of these, `v++` compiles, links, and writes a program called `a.out`.

| Option | Result |
| --- | --- |
| `-c` | an object file, without linking |
| `-S` | assembly code |
| `-E` | the source after preprocessing |
| `-fsyntax-only` | only messages: `v++` checks the source and writes no file |
| `-o FILE` | the output goes to `FILE` |
| `-x LANGUAGE` | reads the files after it as `LANGUAGE`, such as `c` or `c++` |
| `-v` | shows each step as it runs |
| `-###` | shows the steps without running them |

## Choose the language

| Option | Effect |
| --- | --- |
| [`-std=STANDARD`](options/language-standard.md) | chooses the edition of C or C++ |
| `-fno-exceptions` | turns off C++ exceptions |
| `-fno-rtti` | turns off run-time type information |
| `-fsigned-char`, `-funsigned-char` | makes plain `char` signed or unsigned |
| `-fms-extensions` | accepts Microsoft's extensions |
| `-ffreestanding` | compiles for a system that may have no C library |
| `-fno-builtin` | treats functions such as `memcpy` as ordinary functions |

## Control warnings and messages

| Option | Effect |
| --- | --- |
| `-WNAME`, `-Wno-NAME` | turns a warning on or off; see [Warnings](warnings.md) |
| [`-Werror`](options/werror.md) | turns warnings into errors |
| `-w` | turns off all warnings |
| `-ferror-limit=N` | stops after `N` errors, or never if `N` is 0 |
| `--explain=ID` | explains a message; see [Reading a message](diagnostics.md) |

## Debug

| Option | Effect |
| --- | --- |
| [`-g`](options/debug-info.md) | adds debug information |
| `-gdwarf-VERSION` | adds it in DWARF version 2, 3, 4, or 5 |
| `-fdebug-prefix-map=OLD=NEW` | records paths that start with `OLD` as if they started with `NEW` |

## Optimize

| Option | Effect |
| --- | --- |
| `-O0`, `-O1`, `-O2`, `-O3` | optimizes more the higher the number; see [Optimization](../OPTIMIZATION.md) |
| `-Os`, `-Oz` | optimizes with size in mind |
| [`-fwrapv`](options/wrapv.md) | makes signed integers wrap when they overflow |
| `-fno-strict-aliasing` | allows for code that reads an object through a pointer to another type |
| `-ffp-contract=HOW` | says whether `a * b + c` can be one operation: `off`, `on`, `fast`, or `fast-honor-pragmas` |
| `-ffp-model=MODEL` | sets all floating-point options at once: `precise`, `strict`, `fast`, or `aggressive` |

## Add checks to the program

| Option | Effect |
| --- | --- |
| [`-fstack-protector`](options/stack-protector.md) | stops the program when an array on the stack overflows |
| `-fcf-protection=WHAT` | checks jumps on x86-64: `branch`, `return`, `full`, or `none` |
| `-ftrivial-auto-var-init=zero` | sets variables without a value to zero |
| `-fsanitize=array-bounds` | checks array indexes; the only sanitizer check that works so far |

## Find headers and define macros

| Option | Effect |
| --- | --- |
| `-D NAME=VALUE`, `-U NAME` | defines or removes a macro |
| `-I DIR` | looks for headers in `DIR` |
| `-isystem DIR` | looks for headers in `DIR`, and gives no warnings for them |
| `-include FILE` | reads `FILE` before the source |
| `-MD`, `-MMD` | writes a list of the headers used, with or without the system's, for make or Ninja |
| `-MF FILE` | writes that list to `FILE` |
| `-H` | shows each header as `v++` opens it |
| `-emit-pch` | makes a precompiled header |
| `-include-pch FILE` | uses a precompiled header |

## Link

| Option | Effect |
| --- | --- |
| `-l NAME` | links the library `NAME` |
| `-L DIR` | looks for libraries in `DIR` |
| `-shared` | makes a shared library |
| `-static` | links without shared libraries |
| `-Wl,OPTION,...` | passes options to the linker |
| `-stdlib=LIBRARY` | chooses the C++ library: `libc++`, `libstdc++`, or `platform` |
| `-pthread` | compiles and links a program that uses threads |

## Control the generated code

| Option | Effect |
| --- | --- |
| `-fPIC` | makes code that can go in a shared library |
| `-fvisibility=KIND` | sets which symbols a shared library shows: `default`, `hidden`, `internal`, or `protected` |
| `-ftls-model=MODEL` | sets how the program finds thread-local variables |
| `-ffunction-sections` | puts each function in its own section, so that the linker can drop unused ones |

## Compile for another system or processor

| Option | Effect |
| --- | --- |
| `--target=TRIPLE` | compiles for another system; see [Platforms](platforms.md) |
| `--sysroot=DIR` | looks for that system's headers and libraries in `DIR` |
| `-march=CPU` | uses every instruction that `CPU` has |
| `-mFEATURE`, `-mno-FEATURE` | uses or avoids one processor feature, such as `avx2` |
| `-mcmodel=MODEL` | sets how far apart code and data can be |
