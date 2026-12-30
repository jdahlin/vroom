# Compared with clang

`v++` compiles faster than clang, and the programs it makes are somewhat slower. This page says by how much, so you can tell whether that suits you.

The figures are for clang 23.1.6 and `v++` on x86-64 Linux, from December 27, 2026. Both change quickly, so try your own program before you decide.

## Time to compile

Optimized C gains the most. This is processor time in seconds, on one core:

| Program | Level | clang | `v++` | How much faster |
| --- | --- | ---: | ---: | ---: |
| SQLite, one large C file | `-O0` | 0.68 | 0.38 | 1.8 times |
| | `-O2` | 10.67 | 1.49 | 7.2 times |
| Stockfish, 23 C++ files | `-O0` | 21.9 | 8.8 | 2.5 times |
| | `-O2` | 25.3 | 9.2 | 2.8 times |

`v++` was built with the `release` preset, which makes a faster compiler than the ordinary one. [Build vroom](development/building.md) says how to get it. For a project with many C++ files, [vbuild](vbuild.md) can save more.

## Speed of the program

Without optimization, the programs run at the same speed. At `-O2`, half of the 95 small benchmarks took at least 10% longer than with clang:

| Compared with clang | `-O0` | `-O1` | `-O2` |
| --- | ---: | ---: | ---: |
| Average time | the same | 16% longer | 22% longer |
| The benchmark in the middle | the same | 6% longer | 10% longer |

The average hides large differences. Calculations on matrices and grids can take three to four times as long. Larger programs were closer: SQLite's own speed test took 6% longer, and Stockfish looked at 8% to 20% fewer positions per second.

## Size of the program

At `-O0` the code is about as large as clang's. With optimization it's larger: at `-O2`, SQLite's was 29% larger and Stockfish's 83%.

## Mixing the two

You can link object files from `v++` with those from clang or GCC, in C and in C++. They use the same calling conventions, class layouts, and symbol names. Stockfish built with half of its files from each compiler gives the same results as when one compiler builds all of it.

This means you can move a project over one library at a time, or keep clang for the part where speed matters most. Files compiled with `-flto` are the exception, because each compiler has its own format for those.

## What clang has and `v++` doesn't

- [sanitizers, coverage, and profiles](option-support.md)
- [many warnings](warnings.md)
- [some systems and processors](platforms.md)
- plugins, and tools such as clang-tidy and clang-format

A good way to combine them is to build with `v++` while you work, and to have clang or GCC check the code now and then.
