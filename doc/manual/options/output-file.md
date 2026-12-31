# Output file: `-o`

`-o` names the file that `v++` writes.

```sh
v++ main.cpp -o program
v++ -c main.cpp -o build/main.o
```

Without it, a program is called `a.out`, and an object file is named after its source. `-o -` writes to the terminal, which is useful with [`-S`](assembly.md).

One name can't hold several files. If you compile two sources with `-c` and one `-o`, you get an error.
