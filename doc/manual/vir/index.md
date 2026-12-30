# VIR

VIR is the form your code takes between the C or C++ you wrote and the machine code that runs. Every function goes through it, at every optimization level, and all [optimization passes](../passes.md) work on it. You need these pages to read what `v++` prints with `-fvir-dump-after`, to write a test for a pass, or to change the code generator.

If you know LLVM IR, a lot looks familiar. [The differences](#compared-with-llvm-ir) are at the end of this page.

## A first function

This C++ function adds up an array:

```cpp
int sum(const int *v, long n) {
  int total = 0;
  for (int i = 0; i < (int)n; i++)
    total += v[i];
  return total;
}
```

In VIR, after a few passes, it's four blocks:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/vir-function.svg"
</figure>

A **function** is a list of **blocks**. The instructions of a block run from top to bottom, and the last one says where to go next. Each arrow into the loop's block `b1` passes the values that `total` and `i` have this time.

An **instruction** takes values and gives a new one:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/vir-instruction.svg"
</figure>

A value such as `v10` gets its content in one place and never changes. This is called static single assignment, or SSA. To find out where an operand comes from, you look for the one line that defines it.

## Print the VIR of your code

```console
$ v++ -O2 -fvir-dump-after=all -fvir-dump-only -S -o /dev/null sum.cpp
```

This prints each function once after it's built, and again after each pass that changed it. [Print, run, and test VIR](tools.md) explains the options, and how to run a function without compiling it.

## The language

| Page | What you find there |
|---|---|
| [Structure of a file](structure.md) | Names, comments, and literals. Targets, symbols, data, functions, and stack slots |
| [Types and constants](types.md) | The 14 types of values, and how constants are written |
| [Blocks and control flow](control-flow.md) | Block parameters, loops, and which values a block can use |
| [Signatures and calls](calls.md) | How arguments and results are passed |
| [Memory and pointers](memory.md) | What a pointer may access, volatile and atomic accesses, and alias tags |
| [Floating point](floating-point.md) | Rounding, NaN, and the types VIR doesn't have |
| [Undefined behavior and optimization](semantics.md) | What a program must not do, and what a pass may do |
| [Rules for a valid function](verifier.md) | Everything the verifier checks, by rule number, and the size limits |
| [Print, run, and test VIR](tools.md) | The options of `v++`, and `virtest` |

## The instructions

[All instructions](instructions.md) is an alphabetical list. They're described in groups:

| Group | Instructions for |
|---|---|
| [Terminators](instructions/terminators.md) | Ending a block: branches, `switch`, return |
| [Integer arithmetic](instructions/integer.md) | Adding, multiplying, dividing |
| [Bits and shifts](instructions/bits.md) | Logic, shifts, counting bits |
| [Floating-point arithmetic](instructions/floating-point.md) | Arithmetic on `f32` and `f64` |
| [Comparison and selection](instructions/comparison.md) | Comparing, and choosing between two values |
| [Conversions](instructions/conversions.md) | Changing the type or the width |
| [Memory](instructions/memory.md) | Loads, stores, copies, and addresses |
| [Atomic operations](instructions/atomics.md) | Memory shared between threads |
| [Calls and arguments](instructions/calls.md) | Calls, parameters, variable arguments, inline assembly |
| [Stack and system](instructions/system.md) | `alloca`, `setjmp`, traps, and barriers |
| [Vectors](instructions/vectors.md) | Several numbers at a time |
| [Exceptions and coroutines](instructions/exceptions.md) | Landing pads and suspension |
| [Instructions for one target](instructions/targets.md) | x86-64 and WebAssembly |

## From VIR to machine code

After the last pass, the code generator chooses machine instructions and a register for each value. Some values never reach a register, because the instruction that uses them does the work too. Here the comparison `v5` stays in the processor's flags:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/vir-lowering.svg"
</figure>

VIR is made for one target from the start. The sizes of types and the way arguments are passed are already decided, so you can't take the VIR made for x86-64 and compile it for arm64.

## Compared with LLVM IR

Both are in SSA form, and many instructions have the same names. These are the differences you notice first:

| | VIR | LLVM IR |
|---|---|---|
| Values from several ways into a block | Parameters of the block | `phi` instructions at the top of the block |
| Undefined values | None. Each value has definite bits | `undef` and `poison` |
| An `add` marked `nsw` overflows | Undefined at once | Undefined when somebody uses the result |
| A `short`, a `bool` | An `i32`. Loads and stores say how many bytes they move | `i16`, `i1` |
| Structures and arrays | Bytes in memory | Types of their own |
| An address in an array | `mul`, `add`, and [`ptradd`](instructions/memory.md#ptradd) | `getelementptr` |
| The result of a comparison | An `i32`, 0 or 1. Anything but 0 is true | An `i1` |
| A function's signature | Says which registers and memory are used | Says the types |

VIR belongs to one version of the compiler. There's no promise that the next one reads the same text.

The developers' own specification, with the layout in memory and the reasons for each decision, is [`doc/SPEC-vir.md`](https://github.com/jdahlin/vroom/blob/main/doc/SPEC-vir.md).
