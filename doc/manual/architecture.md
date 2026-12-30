# How vroom works

vroom turns your source into a program without the help of another compiler. This page follows a file through `v++`, and then compares the parts with those of clang and GCC. You don't need any of it to use vroom, but it helps when you read a message, choose options, or want to change the compiler.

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

## What's shared with clang and GCC

vroom is meant to take the place of clang without changes to your project. On the outside, it therefore does what clang does. The inside is its own.

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/compared-with-clang.svg"
</figure>

### The same on the outside

| | How |
| --- | --- |
| Options | `v++` takes [clang's options](options.md), most of which are GCC's too |
| Messages | they look like clang's, so editors and scripts that read those can read these |
| Predefined macros | the same as clang 23's, with `__clang__` and `__GNUC__` among them |
| Extensions | most of GCC's and clang's attributes, built-in functions, and inline assembly |
| Object files | the same calling conventions, class layouts, symbol names, and exceptions |
| Debug information | DWARF, for `gdb` and `lldb` |
| Dependency files | the same format, for `make` and Ninja |

Because the object files agree, you can [mix them](comparison.md#mixing-the-two) with those from clang and GCC. Those agreements are public documents, such as the Itanium C++ ABI, and not something that clang or GCC decides. For Windows, vroom follows Microsoft's ABI.

To your code, `v++` looks like clang 23. There's no macro that tells them apart.

### The same parts of the system

vroom doesn't replace everything. These come from your computer, and are the same files that clang and GCC use:

- the C library, such as glibc, with its headers and startup files
- the C++ library, `libstdc++` or `libc++`
- on Linux, GCC's support library `libgcc`, which among other things unwinds the stack for exceptions
- on Linux, the headers that belong to a compiler, such as `<stddef.h>` and `<immintrin.h>`, which come from clang or GCC

This is why you need a compiler package installed on Linux. vroom has replacements for the last two, but doesn't use them by default yet. The headers for Arm's vector instructions, `<arm_neon.h>` and others, are already its own.

### Different on the inside

vroom contains neither LLVM nor GCC. Its front ends, optimizer, assembler, and linkers are its own code, with their own strengths and their own bugs.

| | vroom | clang | GCC |
| --- | --- | --- | --- |
| Compile one file | in one process | in one process | the compiler, then the assembler |
| Link | in the same process | another program, `ld` or `lld` | another program, `ld` |
| Optimizer works on | VIR | LLVM IR, then machine IR | GIMPLE, then RTL |
| Compile a project | `vbuild`, in one process | a process for each file | a process for each file |
| Check of the registers | each time you compile | not in ordinary builds | not in ordinary builds |
| Optimize when linking | on Linux | on all systems | on most systems |
| Processors | x86-64, arm64, WebAssembly | many more | many more |

Two of clang's features can't exist in the same form. Plugins for clang need its insides, and `-emit-llvm` has nothing to write. Tools such as clang-tidy still work on your source, since they bring their own copy of clang.

Some data has been taken from clang once and is kept in vroom's source: its list of built-in functions, and the answers to questions such as `__has_feature`. No clang is needed for that when you compile.

### Where the speed comes from

[Compiling is faster](comparison.md) than with clang, most of all for optimized C. vroom goes through one form, VIR, where clang goes through two, and it has fewer optimizations than LLVM. That second reason has a price: the programs it makes are somewhat slower. For a program with many files, it also helps that no new processes are started, and that headers don't have to be read again for each file.

## Find your way in the source

The [source](https://github.com/jdahlin/vroom/tree/main/src) follows the same steps:

| Step | Directory in `src/` |
| --- | --- |
| Command line | `command/` |
| Deciding which jobs to run | `vroom/`, which other programs can use as a library |
| Lexer and preprocessor | `frontend/lex/`, `frontend/pp/` |
| C++, C, and Rust | `frontend/cplusplus/`, `frontend/c/`, `frontend/rust/` |
| From the languages to VIR | `codegen/`, `frontend/cplusplus/sema/lower/` |
| VIR, passes, and registers | `vir/` |
| Machine code for each processor | `arch/x64/`, `arch/a64/`, `arch/wasm/` |
| Assembler, objects, and linker | `as/`, `obj/`, `ld/` |
| File format of each system | `platform/` |

Most directories have a README. To build and test vroom, see [Building and testing](../BUILDING.md).
