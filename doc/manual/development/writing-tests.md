# Write a test

Most tests are a small program and a file with what it should print. This page adds one for C++.

## Add a program

Put a new file in `src/test/cxx/run`, for example `lambda-in-loop.cpp`:

```cpp
//% test run
#include <stdio.h>

int main() {
  int total = 0;
  for (int i = 0; i < 4; i++)
    [&] { total += i; }();
  printf("%d\n", total);
}
```

The lines with `//%` tell `vtest` what to do. `test run` means to compile the program and run it.

## Record the result

Run it with `--bless`, which writes down what the program printed:

```sh
build/linux/src/vtest cxx-run -k lambda-in-loop --bless
```

This makes `lambda-in-loop.expect`. Read it before you commit it. `--bless` believes whatever `v++` does, right or wrong.

```text
vtest-expect exit=0
6
```

The first line is the exit status, and the rest is what the program printed.

From now on, the test fails if the output or the exit status changes.

## More instructions for vtest

| Line | Does |
|---|---|
| `//% flags -DWIDTH=7` | Compiles with these options |
| `//% requires os=linux` | Runs the test only there. `arch`, `abi`, and `opt` work too |
| `//% units other.cpp` | Adds another source file |
| `//% tags lambda` | Lets you select it with `-m lambda` |
| `//% xfail bug=#1825` | Says that it fails because of a known bug |
| `//% skip` | Doesn't run it |

`parametrize` runs the same program several times, with other values:

```cpp
//% test run
//% parametrize (w)
//%   7
//%   31
//% flags -DWIDTH=${w}
```

## Test an optimization

A test for a pass is a file of [VIR](../vir/index.md) in `src/test/vir/pass/NAME/`. A file named `change-*.vir` has code that the pass has to change, and `keep-*.vir` has code that it must leave alone. The comment at the top says what to run:

```text
; PASSES: canon,simplify
; EQUIV: @f 1 2 ; @f -1 0
```

`EQUIV` runs the function before and after the pass with these arguments, and compares. `--bless` adds the expected VIR to the end of the file.

## Rules for tests

A test for a bug has to fail without the fix. Try it.

If you mark a test with `xfail`, name the issue. When the bug is fixed, the test passes, `vtest` reports that as an error, and the marker goes away in the same change.

To see every expected failure, run `vtest --list-xfails`. Add an issue number, a directory or a target to see only those: `vtest --list-xfails '#2136'`.

There are no lists of known failures. What's special about a test is in the test.
