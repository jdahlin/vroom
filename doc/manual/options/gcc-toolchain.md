# Choose a GCC installation: `--gcc-install-dir`

On Linux, `v++` borrows the C++ library and some startup files from an installed GCC. It takes the newest. If you have several, or keep one in an unusual place, these options choose.

```sh
v++ --gcc-install-dir=/usr/lib/gcc/x86_64-linux-gnu/14 main.cpp -o main
```

`--gcc-toolchain=DIR` takes a directory that has `lib/gcc` in it and picks the newest version there.

[`-v`](show-steps.md) prints the choice in the line `Selected GCC installation`.

A newer library can make your program depend on a newer system. If a program fails elsewhere with ``version `GLIBCXX_3.4.32' not found``, choosing an older GCC is one way to fix it.

Two more options replace other parts. `-B DIR` looks in `DIR` first for startup files such as `crt1.o`, and `-resource-dir=DIR` says where vroom's own headers are.
