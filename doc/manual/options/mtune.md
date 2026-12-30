# Tune for a processor: `-mtune`

`-mtune=CPU` chooses among instructions that every processor has, and picks those that are fastest on `CPU`. Unlike [`-march`](march.md), it never stops the program from running elsewhere.

```sh
v++ -O2 -march=x86-64-v3 -mtune=znver5 main.cpp -o main
```

If you give only `-march`, `v++` tunes for that processor as well.

It changes a few details on x86-64 at present, such as how many registers a vectorized sum uses on Zen 5. For most code you get the same instructions with or without it.
