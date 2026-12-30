# How far options are supported

`v++` accepts nearly all of clang's options, so that you can use it in an existing build. Accepting an option isn't the same as doing what it says. If your project depends on one of the options here, read this page before you switch.

For everything else, look the option up in [Command-line options](options.md). Its page says what's missing.

## What you can't do yet

These need clang or GCC. `v++` takes the options, does nothing, and gives a warning:

| You want | Options |
| --- | --- |
| to find memory bugs and races | `-fsanitize=address`, `thread`, `memory`, `undefined` |
| to see which lines your tests run | `--coverage`, `-fprofile-instr-generate` |
| to optimize with a profile | `-fprofile-generate`, `-fprofile-use` |
| OpenMP | `-fopenmp`, so the program runs in one thread |
| smaller debug information | `-gsplit-dwarf`, `-gz` |

[Options without effect](options/not-implemented.md) has the complete list.

## What works in part

| Option | The difference from clang |
| --- | --- |
| [`-Wall`, `-Wextra`](warnings.md) | finds less, most of all in C++ |
| [`-fsanitize=array-bounds`](options/sanitize.md) | only with `-fsanitize-trap=array-bounds`, so there's no message |
| [`-g1`, `-gline-tables-only`](options/debug-info.md) | writes as much as `-g` |
| [`-Os`](options/optimization-level.md) | the program is about as large as with `-O2` |
| [`-ffast-math`](options/fast-math.md) | makes little difference to speed so far |
| [`-fcf-protection`](options/cf-protection.md) | protects jumps, but not returns |
| [`-ftrivial-auto-var-init`](options/auto-var-init.md) | `=zero` works, and `=pattern` does nothing |
| [`-flto`](options/link-time-optimization.md) | only on Linux |
| [`-include-pch`](options/precompiled-header.md) | works, but saves no time |
| [`-static-pie`](options/static.md) | gives an error |

## What's ignored without a warning

Two options may surprise you. `-fuse-ld=lld` still links with vroom's own linker, because `v++` has no other. `-fmodules` makes no difference, since headers are always read as text; [C++20 modules](options/modules.md) don't need it.

## Check your own build

`v++` marks an option that does nothing with `[-Wunused-command-line-argument]`, so you can search the output of your build for that name:

```console
$ v++ -fopenmp main.cpp -o main
v++: warning: -fopenmp is not implemented yet: OpenMP's pragmas are ignored [-Wunused-command-line-argument]
```

With `-Werror` it's an error, and the build stops. To carry on without the feature, add [`-Qunused-arguments`](options/unused-arguments.md).

A misspelled option is an error, as in clang. A misspelled warning, such as `-Wunusd`, is only a warning.
