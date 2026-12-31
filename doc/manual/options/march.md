# Processor: `-march`

`-march=CPU` lets `v++` use every instruction that a processor has. The program can get faster, and no longer runs on older ones.

```sh
v++ -O2 -march=x86-64-v3 main.cpp -o main
```

Without it, you get code for any x86-64 or arm64 processor. The `x86-64-v` levels are a good middle way when you ship one program to many people:

| Level | Adds | Found in |
| --- | --- | --- |
| `x86-64-v2` | SSE4.2, `popcnt` | nearly everything since 2009 |
| `x86-64-v3` | AVX2, BMI, FMA | most desktops and servers since 2015 |
| `x86-64-v4` | AVX-512 | many servers, and AMD's Zen 4 and later |

You can also name a processor, such as `znver5` or `skylake`. [x86-64](../processors/x86-64.md) lists the names, and says which instructions `v++` then uses.

On arm64, the option decides whether `v++` uses the newer atomic instructions, and which macros tell a program what the processor has. [arm64](../processors/arm64.md) has the details. For WebAssembly, `-mcpu` chooses [a set of features](../processors/webassembly.md).

A program that uses an instruction the processor lacks stops with `Illegal instruction`.

## `-march=native`

`native` means the processor you're compiling on, with everything it has. It's for programs that you run on the same machine. [`-mtune=native`](mtune.md) tunes for that processor, and the program still runs elsewhere.
