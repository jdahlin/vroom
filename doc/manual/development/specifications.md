# Specifications

vroom is written against public standards, so that its object files and programs work together with those of other compilers. This page lists them, and shows how the code refers to them.

## Languages

| Specification | For |
|---|---|
| C++20, with the parts of later standards that are [supported](../language-standards.md) | C++ |
| C89 to C23 | C |
| GCC's and clang's documentation | Extensions |

## Calling conventions and C++ classes

| Specification | For |
|---|---|
| Itanium C++ ABI | Class layout, virtual tables, symbol names, and exceptions, except on Windows |
| System V ABI for x86-64 | Calls on Linux |
| AAPCS64, with Apple's changes | Calls on arm64 |
| Microsoft's ABI for x64 and arm64 | Everything on Windows. The parts for C++ aren't published |

## Files

| Specification | For |
|---|---|
| ELF, with the additions for each processor | Linux |
| Mach-O | macOS |
| PE and COFF | Windows |
| DWARF 4 and 5 | Debug information |
| SARIF 2.1.0 | [Messages for other programs](../diagnostics.md) |

## Processors and numbers

| Specification | For |
|---|---|
| Intel's and AMD's manuals | x86-64 instructions |
| Arm's architecture manual | arm64 instructions |
| The WebAssembly specification | WebAssembly |
| IEEE 754 | Floating point |

## How the code refers to them

A comment names the rule that the code carries out. In the C++ front end, these forms are checked by a program:

| In a comment | Refers to |
|---|---|
| `[expr.add]`, `[class.mem]/3` | A section of the C++ standard, and a paragraph in it |
| `[abi:NAME]` | A part of the Itanium C++ ABI |
| `[ext:NAME]` | An extension of clang or GCC |
| `[impl.NAME]` | A choice that the standard leaves to the compiler |

The messages of `v++` end with the same section names, so from an error you can find both the standard and the code. The texts themselves aren't in the repository, because their licenses don't allow it. `src/scripts/fetch-testsuites.sh spec` gets the C++ standard.

[`STANDARDS.md`](https://github.com/jdahlin/vroom/blob/main/doc/STANDARDS.md) says which tests cover each one.
