# How v++ optimizes

Optimization makes your program faster or smaller without changing what it does. You choose how much with [`-O`](../options/optimization-level.md): `-O0` for debugging, `-O2` for a program that you ship. These pages show what `v++` does with your code at `-O2`, and how to write code that it can do more with.

The work is done by [passes](../passes.md), each with one idea, one after the other:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/optimization-passes.svg"
</figure>

A pass often makes work for the next one. When a function has been copied to where it's called, its arguments are known. A comparison can then turn out to be always true, and a branch disappears.

## What's covered where

| Page | Explains |
|---|---|
| [Functions and calls](functions.md) | Inlining, calls that become jumps, and the stack frame |
| [Variables and memory](memory.md) | Why most variables never reach memory, and what keeps them there |
| [Loops](loops.md) | Moving work out of loops, unrolling, and vector instructions |
| [All passes](../passes.md) | Each pass by itself, with an example before and after |

## Find out what happened

To see the machine code, use [`-S`](../options/assembly.md):

```sh
v++ -O2 -S -o - main.cpp
```

To see the steps, [print the VIR](../vir/tools.md#print-the-vir) after each pass. If you want to know whether a certain pass matters for your program, turn it off with its option or with `-fvir-passes=-NAME`, and measure again.

## What to write

Clear code usually optimizes well. The following helps in particular:

- Mark functions that only one file uses `static`, or put them in an unnamed namespace. The compiler then knows all their callers.
- Put the definition of a small function in a header, or use [`-flto`](../options/link-time-optimization.md), so that it can be inlined into other files.
- Keep data in arrays that you go through from start to end.
- Take a copy of a global variable or a member if a loop uses it often.
- Tell the processor you have with [`-march`](../options/march.md), if the program doesn't have to run on older ones.
