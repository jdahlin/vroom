# Frame pointer: `-fno-omit-frame-pointer`

A frame pointer is a register that marks where each function's part of the stack begins. Optimized code does without, which frees the register for other use. `-fno-omit-frame-pointer` keeps it.

Profilers such as `perf` and tools in the kernel can then follow the chain of calls quickly:

```sh
v++ -O2 -g -fno-omit-frame-pointer main.cpp -o main
perf record --call-graph fp ./main
```

It usually costs a percent or two in speed, and many Linux distributions now build everything this way.

`-fno-asynchronous-unwind-tables` is about the other way to follow calls, a table in the program. Leaving the table out makes the file smaller, but then debuggers may not show who called a function. C++ code with exceptions needs the table and keeps it.
