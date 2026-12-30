# Print, run, and test VIR

`v++` can print the VIR of your code at each step, and `virtest` checks, runs, and optimizes a function that you wrote or changed yourself.

## Print the VIR

| Option | Prints |
|---|---|
| `-fvir-dump-after=all` | Every function after it's built, and again after each pass that ran |
| `-fvir-dump-after=PASS` | The functions after one pass, for example `promote`. `canon` shows them as they were built |
| `-fvir-dump-after=PASS@F` | Only the function with the mangled name `F` |
| `-fvir-dump-only` | Nothing more. With one of the others, `v++` stops after the last dump and writes no code |

The text goes to standard error:

```console
$ v++ -O1 -fvir-dump-after=canon -fvir-dump-only -S -o /dev/null twice.cpp
; function _Z5twicei after canon
vir 1
target x86_64-linux
sig %s0 = (int 4) -> int 4

func @_Z5twicei %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = add v1, v1 nsw
  v3:i64 = ext.4u v2
  ret v3
}
```

[Optimization passes](../passes.md) lists the names of the passes.

## Choose the passes

`-fvir-passes=` changes which passes run, for one compilation:

| Value | Does |
|---|---|
| `-NAME` | Leaves out a pass |
| `+NAME` | Adds a pass that's off |
| `only=A+B` | Runs only these passes, and those that the code generator needs |
| `verify` | Checks each function after each pass |
| `time` | Measures the passes. Print the times with `-fvir-stats` |

To find out whether a pass is behind a problem, leave it out and look again:

```console
$ v++ -O2 -fvir-passes=-vectorize -c main.cpp
```

## Check the VIR

`-fvir-verify` runs the [verifier](verifier.md) on each function that's built. `-fvir-passes=verify` runs it after each pass as well. If a function breaks a rule, that's a bug in vroom, and compilation stops with an error.

## Test a file with virtest

`virtest` is built together with vroom, and isn't installed. It reads a file of VIR, checks it, and prints it again. With `--passes`, it runs passes in between. Put this in `seven.vir`:

```rust
vir 1
target x86_64-linux
sig %s = (int) -> int

func @seven %s {
b0:
  v0:i64 = param 0.0
  v1:i64 = add v0, 3
  v2:i64 = add v1, 4
  ret v2
}
```

```console
$ virtest --passes simplify,dead-values,compact seven.vir
vir 1
target x86_64-linux
sig %s0 = (int) -> int

func @seven %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = add v0, 7
  ret v1
}
```

If you change `v0` in the first `add` to a value that doesn't exist or has the wrong type, `virtest` says which rule is broken.

## Run a function

`--run` runs each function in an interpreter. You give the arguments with `--args`:

```console
$ virtest --run --args 35 seven.vir
; @seven: ok
ret i64:0x2a
```

The interpreter stops when a function does something [undefined](semantics.md#undefined-behavior), and says what it was. It doesn't run calls to other functions. A call gives a made-up value, and is written to the log together with its arguments. Inline assembly, exceptions, variable arguments, and most [target instructions](instructions/targets.md) aren't supported.

## Compare before and after

`--equiv` runs each function before and after the passes, with many arguments, and compares the results:

```console
$ virtest --equiv --passes simplify seven.vir
equiv: 1 functions: 1 equal, 0 differ, 0 unwritten before, 0 ub before, 0 unsupported, 0 timeout, 0 failed
```

This finds many mistakes in a pass, but it's no proof. [TESTING.md](https://github.com/jdahlin/vroom/blob/main/doc/TESTING.md) describes how the tests of the passes are written.
