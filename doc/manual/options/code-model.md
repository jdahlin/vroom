# Distance between code and data: `-mcmodel`

`-mcmodel` says how far apart the parts of a program can be. The default, `small`, assumes that code and data fit in 2 GB, and nearly every program does.

| Model | For |
| --- | --- |
| `small` | ordinary programs |
| `kernel` | the Linux kernel, on x86-64 |
| `medium`, `large` | programs with more than 2 GB of data or code |
| `tiny` | programs under 1 MB, on arm64 |

`v++` accepts the option, but on x86-64 it makes the same code for `small`, `medium`, and `large` in simple programs. If the linker complains that a relocation is out of range, it doesn't help. Allocate large arrays while the program runs, with `new` or `mmap`, instead of declaring them as global variables.
