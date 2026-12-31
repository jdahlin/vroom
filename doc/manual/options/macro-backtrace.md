# Errors inside macros: `-fmacro-backtrace-limit`

When an error is in a macro that uses another macro, `v++` shows how it got there, one note per step. It shows six steps and skips the middle ones if there are more. `-fmacro-backtrace-limit=N` changes the number, and 0 shows all of them.

```console
$ v++ -x c -fno-caret-diagnostics -fmacro-backtrace-limit=2 -c limits.c
limits.c:8:9: error: use of undeclared identifier 'nope'
limits.c:1:14: note: expanded from macro 'A'
note: (skipping 5 expansions in backtrace; use -fmacro-backtrace-limit=0 to see all)
limits.c:7:18: note: expanded from macro 'G'
```

In C++, `v++` reports the line where you used the macro and doesn't show the steps yet. To find out what the macro became, look at the output of [`-E`](preprocess.md).
