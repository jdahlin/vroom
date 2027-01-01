# Run the tests

All tests are run by one program, `vtest`, which is built together with vroom. Run it in the top directory of the repository:

```sh
build/linux/src/vtest --tests -L fast -j 8
```

This is the fast set, on 8 cores. Without `-j`, the tests use all cores. A change to one part needs only the tests of that part.

## Choose a suite

A suite is a group of tests of one kind. To run one, give its name:

```sh
build/linux/src/vtest cxx-run -j 8
```

| You changed | Run |
|---|---|
| The C++ front end | `cxx-run`, `sema`, `cxx-spec`, `cxx-mangle-unit` |
| The C front end | `vcc`, `gcc`, `tcc` |
| An optimization pass | `vir`, `vir-shape`, `vir-equiv` |
| The code generator | `cxx-run` and `vcc` with each of `-O 0`, `-O 1`, `-O 2`, and `-O 3`, and `asm-shape` |
| The assembler | `vas-obj` |
| The linker | `vlink-opts`, `vlink-dyn` |
| Messages | `diag` |
| Debug information | `debug-info`, `dwarf` |

`vtest --help` lists all of them.

## Choose cases

| Option | Does |
|---|---|
| `-k TEXT` | Runs the cases that have the text in their name. `and`, `or`, and `not` work |
| `-O 2` | Compiles the programs with `-O2` |
| `-x` | Stops at the first failure |
| `--failed` | Runs what failed the last time |
| `--vflags 'OPTIONS'` | Gives more options to `v++` |
| `-v` | Prints a line for each case |
| `--keep` | Keeps the files that were made |

This runs one group of programs in C++, compiled with `-O2`:

```sh
build/linux/src/vtest cxx-run -O 2 -k lambda-capture
```

The files of a failed case are in `build/vtest-failed`.

## Run what the pull request runs

`vtest --tests` runs the registered tests of all kinds, and `--preset` chooses a group, such as `x86` or `generic`. To configure, build, and test in one go, the way the servers do it:

```sh
cd src
cmake --workflow --preset x86
```

The groups have the names of the jobs: `arm64`, `generic`, `x86`, `checks`, `passes`, `asan`, `tsan`, `musl`, `macos`, `msvc`, `windows`, and `gcc`.

## Check the source

```sh
build/linux/src/vtest --check all --check
```

This looks for things that a compiler doesn't mind but a reviewer does, such as a module that uses one it shouldn't.

## Test with real projects

vroom also builds large programs and runs their own tests. [Programs it builds](../programs.md) lists them. They take long, so they're a group of their own:

```sh
build/linux/src/vtest --tests --preset packages
```

You need [vcpkg](https://github.com/microsoft/vcpkg) for this.

[`TESTING.md`](https://github.com/jdahlin/vroom/blob/main/doc/TESTING.md) has every option, the tests for other systems, the benchmarks, and fuzzing.
