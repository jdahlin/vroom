# What vroom shares with clang and GCC

vroom is meant to take the place of clang without changes to your project. On the outside, it therefore does what clang does. The inside is its own.

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/compared-with-clang.svg"
</figure>

## The same on the outside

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

## The same parts of the system

vroom doesn't replace everything. These come from your computer, and are the same files that clang and GCC use:

- the C library, such as glibc, with its headers and startup files
- the C++ library, `libstdc++` or `libc++`
- on Linux, GCC's support library `libgcc`, which among other things unwinds the stack for exceptions
- on Linux, the headers that belong to a compiler, such as `<stddef.h>` and `<immintrin.h>`, which come from clang or GCC

This is why you need a compiler package installed on Linux. vroom has replacements for the last two, but doesn't use them by default yet. The headers for Arm's vector instructions, `<arm_neon.h>` and others, are already its own.

## Different on the inside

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

## Where the speed comes from

[Compiling is faster](comparison.md) than with clang, most of all for optimized C. vroom goes through one form, VIR, where clang goes through two, and it has fewer optimizations than LLVM. That second reason has a price: the programs it makes are somewhat slower. For a program with many files, it also helps that no new processes are started, and that headers don't have to be read again for each file.
