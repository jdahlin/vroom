# Libraries: `-l` and `-L`

`-l NAME` links a library, and `-L DIR` says where to look for it besides the system's directories. The name is without `lib` and the ending, so `-lsquare` finds `libsquare.so` or `libsquare.a`.

```sh
v++ main.cpp -L lib -lsquare -o main
```

If both exist, `v++` takes the shared one, unless you link with [`-static`](static.md).

Put libraries after the files that use them. With other linkers, a static library that comes first may be skipped.

## If the program can't find its library

A shared library is looked up again when the program starts, and `-L` has no say in that:

```console
$ ./main
./main: error while loading shared libraries: libsquare.so: cannot open shared object file: No such file or directory
```

For a library that you ship along with the program, record its place relative to the program:

```sh
v++ main.cpp -L lib -lsquare '-Wl,-rpath,$ORIGIN/lib' -o main
```

If the message says `undefined symbol` when you link, a library or an object file is missing from the command.
