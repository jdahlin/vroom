# How vroom works

vroom turns your source into a program without the help of another compiler. This page follows a file through `v++`. You don't need any of it to use vroom, but it helps when you read a message, choose options, or want to change the compiler.

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/architecture.svg"
</figure>

When you run `v++ main.cpp util.cpp -o program`, everything happens in that one process. It compiles the files at the same time, one processor core for each, and keeps the machine code in memory. The linker then takes it from there, so no object files or assembly files are written along the way. With `-c`, each result goes to a file instead.

The same compiler and linker are part of [`vbuild`](vbuild.md), which builds a whole project in one process. `vasm` and `vlink` are the assembler and the linker as [programs of their own](assembler-linker.md), for builds that call them directly.

## From text to machine code

Take this file, `area.cpp`:

```cpp
int area(int w, int h) {
  return w + 2 * h; // sum
}
```

The picture shows what becomes of the expression in it. The sections after it explain the steps, and how to look at the result of most of them.

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/stages.svg"
</figure>

### Read the text

The lexer cuts the text into tokens: names, numbers, and symbols. It looks at many characters at a time with vector instructions, because a file that includes a few standard headers is easily a megabyte of text.

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/lexer.svg"
</figure>

The preprocessor works on tokens, not on text. It carries out `#include`, `#define`, and `#if`, and gives the rest to the parser one token at a time. If one process compiles several files, a header that they share is cut into tokens only once.

To see what's left after preprocessing, use [`-E`](options/preprocess.md).

### Understand the program

The parser builds a tree that says what belongs together. For C++, the nodes have the names from the standard's grammar.

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/parser.svg"
</figure>

This prints the tree. Here's the part for the `return`:

```console
$ v++ -fsyntax-only -fcxx-dump=syntax area.cpp
...
          jump-statement 2:3
            'return'
            additive-expression 2:10
              'w'
              '+'
              multiplicative-expression 2:14
                '2'
                '*'
                'h'
            ';'
```

Then comes the analysis. It finds out which declaration each name means and which type each expression has, chooses among overloaded functions, fills in templates, and works out constant expressions. Nearly all errors and warnings come from here. For C++, the code is arranged by the chapters of the standard, and that's why many messages end with the name of a section:

```console
bad.cpp:1:19: error: use of undeclared identifier 'x' [basic.lookup.unqual]
```

C has a parser and an analysis of its own, since the languages differ more than they seem to. [Rust](options/rust.md), which is an experiment, has a third.

### Optimize

Each language ends in the same form, called [VIR](vir/index.md). It's a simple language with typed values, blocks, and jumps, and it's nearly the same for every processor. From here on, `v++` doesn't care which language you wrote.

The [optimization passes](passes.md) work on VIR, and [`-O`](options/optimization-level.md) decides which of them run. The same page says [how to print it](passes.md#see-the-passes-at-work). This is `area` after the last pass:

```rust
func @_Z4areaii %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  v3:i32 = trunc v1
  v4:i32 = mul v3, 2 nsw
  v5:i32 = add v2, v4 nsw
  v6:i64 = ext.4u v5
  ret v6
}
```

`-O0` goes the same way, with fewer passes. There's no separate, simpler code generator for debugging.

### Make machine code

First, each value gets a register, or a place on the stack if there are too few registers. A separate check then follows the values through the function to make sure that none is overwritten while it's still needed. It runs every time you compile, at every level, because a mistake here would give you a program that's wrong without a message.

After that, instructions for the processor are chosen, tidied up, and written as machine code:

```console
$ v++ -O2 -c area.cpp
$ objdump -d area.o
...
   0:	d1 e6                	shl    $1,%esi
   2:	8d 04 37             	lea    (%rdi,%rsi,1),%eax
   5:	c3                   	ret
```

No assembly text is made on the way. You get it if you ask, with [`-S`](options/assembly.md). The assembler is only needed for `.s` files and for `asm` in your code, and it's built in.

x86-64, arm64, and WebAssembly each have their own version of this step.

### Link

The linker joins your object files with libraries and startup files from the system. There's one for each file format: ELF for Linux, Mach-O for macOS, PE for Windows, and WebAssembly's own. On Linux, linking uses all processor cores.

With [`-flto`](options/link-time-optimization.md), the object files hold VIR instead of machine code. The linker sees which functions are used and where, and the passes run then, so a small function can be inlined into another file.

## Read more

[What vroom shares with clang and GCC](compared-with-clang.md) compares the parts. [How v++ optimizes](optimization/index.md) goes further into the optimizer, and [VIR](vir/index.md) into the form that it works on. If you want to read the code, start with [The source tree](development/source.md).
