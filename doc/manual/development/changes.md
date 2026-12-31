# Make a change

Nearly every change to vroom has three parts: the code, [a test](writing-tests.md) that fails without it, and the page in this manual that tells people about it. They go in the same pull request.

## An example

Emscripten passes an option that `v++` used to refuse: `-iwithsysroot`, which names a directory for headers inside the sysroot. It took [40 lines](https://github.com/jdahlin/vroom/commit/d773a4cbcab86011b1b5ca72d077983ddfb5b401) to add.

All options are rows in [one table](https://github.com/jdahlin/vroom/blob/main/src/command/clang-options.h), so the new one started there. The row has the option's name, says that a directory follows, and has the line that `--help` prints:

```cpp
Row::joined_or_separate("iwithsysroot", append<&R::sysroot_directories>,
                        "DIR",
                        "As -isystem, for DIR below the sysroot"),
```

A short function then adds the directories to the search, behind those from `-isystem`, because that's the order clang uses.

[The test](https://github.com/jdahlin/vroom/blob/main/src/test/command/clang-command-test.cpp) runs the command line through the same parser, and checks which directories come out. The manual already had a page about [directories for headers](../options/include-directories.md), so the option became one row in its table.

Most changes look like this one. The hard part is finding the place, and the rest of this page is about that.

## Options

An option starts as a row in the table from the example. If it's about one optimization, it has a row in [the list of optimization options](https://github.com/jdahlin/vroom/blob/main/src/vroom/codegen-options.cpp) as well.

Give it a page in the manual, or a place on the page of an option close to it, and add it to [the list of options](../options.md). Some options used to be accepted without doing anything. If yours is one of them, take it off [the list of options that do nothing](../options/not-implemented.md).

## Warnings

A warning belongs next to the code that already knows about the mistake. For C++, that's usually among [the rules of the language](https://github.com/jdahlin/vroom/tree/main/src/frontend/cplusplus/sema/rules). C has [its own directory](https://github.com/jdahlin/vroom/tree/main/src/frontend/cplusplus/c). Use clang's name for the warning, so that people's build files keep working.

Then write its page, and add it to [the list of warnings](../warnings.md). Say whether it works in C, in C++, or both. If you have more to explain, write [a page for `--explain`](https://github.com/jdahlin/vroom/tree/main/doc/diag), which the compiler can print.

## Language features

A new piece of C++ goes through three steps. [The parser](https://github.com/jdahlin/vroom/tree/main/src/frontend/cplusplus/parser) reads the syntax and nothing more. [The analysis](https://github.com/jdahlin/vroom/tree/main/src/frontend/cplusplus/sema) finds out what it means, and [lowering](https://github.com/jdahlin/vroom/tree/main/src/frontend/cplusplus/sema/lower) turns it into VIR. Say in the code [which paragraph of the standard](specifications.md) you're following. The next person has to be able to check it.

In the manual, features of the standard are in [Language standards](../language-standards.md). What GCC and clang have added is in [Extensions](../extensions.md), where the tables say what works in which language.

## The optimizer

[A pass](https://github.com/jdahlin/vroom/tree/main/src/vir/pass) is one file that takes a function in VIR and leaves a better one. [The table of passes](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp) says in which order they run, and at which levels.

Before you write a new pass, look for one that nearly does the job. [The list of passes](../passes.md) shows what each does to a small function. Your pass needs a page there too, and a place in the lists for [each level](../options/optimization-level.md).

A new VIR instruction is rarer. It gets a row in [the table of instructions](https://github.com/jdahlin/vroom/blob/main/src/include/vir/opcode-table.h), and then every processor needs code for it. Describe it in [the manual](../vir/instructions.md) and in [the specification](https://github.com/jdahlin/vroom/blob/main/doc/SPEC-vir.md).

## Machine code

Each processor has [its own directory](https://github.com/jdahlin/vroom/tree/main/src/arch). Run the programs at all four levels when you change something there, since each level uses different parts of the compiler. [Run the tests](testing.md) shows how.

If the compiler made a program that gives the wrong answer, add your bug to [the list of miscompiles](https://github.com/jdahlin/vroom/blob/main/doc/CODEGEN-miscompiles.md). It says what went wrong in the past, so read it before you redesign something.

What users need to know is in [Processors](../processors.md). How functions are called and data is laid out is in [Binary compatibility](../abi.md).

## Everything else

[The assembler and the linker](../assembler-linker.md) share a page. What only one system has is under [Platforms](../platforms.md).

When you move a stage of the compiler, the drawings in [Architecture](../architecture.md) have to follow. And if you get rid of a [known problem](../problems.md), enjoy deleting it.

## When to leave the manual alone

Users don't notice a refactoring. They don't read about a speedup either, or about a bug that was fixed before anybody wrote it down. Those need no words here.

For anything else, search the manual before you write. It may already say that your feature is missing:

```sh
git grep -n iwithsysroot -- doc/manual README.md
```

Run every command that you put on a page, and paste what it really printed. [The style guide](https://github.com/jdahlin/vroom/blob/main/doc/STYLE-docs.md) is short, and worth reading once.
