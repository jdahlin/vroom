# Command-line options

`v++` takes clang's command line. This page has the options most builds use, by purpose; `v++ --help` lists all of them.

An option listed here is not always complete. [How far options are supported](option-support.md) says what each does today, and which ones do nothing.

## Kind of output

| Option | What |
| --- | --- |
| `-c` | compile and assemble, do not link |
| `-S` | compile to assembly |
| `-E` | preprocess only |
| `-fsyntax-only` | check the source, write nothing |
| `-o FILE` | write to `FILE` |
| `-x LANGUAGE` | the language of the inputs after it |
| `-###` | show the jobs, run none |
| `-v` | show the jobs as they run |

## Language

| Option | What |
| --- | --- |
| `-std=STANDARD` | the language's edition; see [Language standards](language-standards.md) |
| `-fno-exceptions` | no exceptions |
| `-fno-rtti` | no run-time type information |
| `-fsigned-char` `-funsigned-char` | whether `char` is signed |
| `-fms-extensions` | Microsoft's extensions |
| `-ffreestanding` | there may be no C library |
| `-fno-builtin` | a function like `memcpy` is not known by its name |

## Warnings and messages

| Option | What |
| --- | --- |
| `-WGROUP` `-Wno-GROUP` | turn a group of warnings on or off |
| `-Werror` | warnings are errors |
| `-w` | no warnings |
| `-ferror-limit=N` | stop after `N` errors; 0 is never |
| `--explain=ID` | explain a diagnostic; see [Diagnostics](diagnostics.md) |

## Debugging

| Option | What |
| --- | --- |
| `-g` | debug information |
| `-gdwarf-VERSION` | of DWARF 2, 3, 4 or 5 |
| `-fdebug-prefix-map=OLD=NEW` | show paths in `OLD` as in `NEW` |

## Optimization and floating point

| Option | What |
| --- | --- |
| `-OLEVEL` | 0, 1, 2, 3, g, s or z; see [Optimization](../OPTIMIZATION.md) |
| `-fwrapv` | signed overflow wraps |
| `-fno-strict-aliasing` | an access of one type may write another |
| `-ffp-contract=HOW` | whether `a * b + c` is one operation: `off`, `on`, `fast`, `fast-honor-pragmas` |
| `-ffp-model=MODEL` | `precise`, `strict`, `fast` or `aggressive` |

## Checks at run time

| Option | What |
| --- | --- |
| `-fstack-protector` | check that no array was written past |
| `-fcf-protection=WHAT` | `branch`, `return`, `full` or `none` |
| `-ftrivial-auto-var-init=HOW` | what a variable without a value has: `zero` or `uninitialized` |
| `-fsanitize=array-bounds` | the one sanitizer check there is |

## Preprocessor and header search

| Option | What |
| --- | --- |
| `-D NAME=VALUE` `-U NAME` | define or undefine a macro |
| `-I DIR` | look for headers in `DIR` |
| `-isystem DIR` | the same, for headers without warnings |
| `-include FILE` | read `FILE` first |
| `-MD` `-MMD` | also list the files read, with or without system headers |
| `-MF FILE` | write that list to `FILE` |
| `-H` | show each header that is read |

## Precompiled headers

| Option | What |
| --- | --- |
| `-emit-pch` | make a precompiled header |
| `-include-pch FILE` | start with one |

## Linking

| Option | What |
| --- | --- |
| `-l NAME` `-L DIR` | link a library; where to look for it |
| `-shared` | make a shared library |
| `-static` | use no shared library |
| `-Wl,WORD,...` | words for the linker |
| `-stdlib=LIBRARY` | the C++ library: `libc++`, `libstdc++` or `platform` |
| `-pthread` | the program has threads |

## Code generation

| Option | What |
| --- | --- |
| `-fPIC` | code for a shared library |
| `-fvisibility=KIND` | `default`, `hidden`, `internal` or `protected` |
| `-ftls-model=MODEL` | how thread-local variables are reached |
| `-ffunction-sections` | each function in a section of its own |

## Target

| Option | What |
| --- | --- |
| `--target=TRIPLE` | compile for `TRIPLE`; see [Platforms](platforms.md) |
| `--sysroot=DIR` | look for the system in `DIR` |
| `-march=CPU` | use what `CPU` has |
| `-mFEATURE` `-mno-FEATURE` | use a feature of the processor, or not |
| `-mcmodel=MODEL` | how far apart code and data may be |
