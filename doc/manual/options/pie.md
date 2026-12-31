# Position-independent programs: `-pie` and `-no-pie`

On Linux, `v++` makes programs that can be loaded at any address. The system picks a new one each time, which makes some attacks harder. You get this without asking, so you rarely need `-pie`.

`-no-pie` makes a program with a fixed address. Some older assembly code needs it, and addresses are the same from run to run, which can help while you debug.

```sh
v++ -fno-pie -no-pie main.cpp -o main
```

`-fno-pie` goes with it when you compile, and `-no-pie` when you link. If the linker says `recompile with -fPIC`, some object was compiled with `-fno-pie` or `-fno-pic` but isn't linked that way.
