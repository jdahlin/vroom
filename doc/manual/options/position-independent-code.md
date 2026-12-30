# Code for shared libraries: `-fPIC`

A shared library can end up at a different address in each program. `-fPIC` makes code that works at any of them. Use it for every file that goes into a [shared library](shared-library.md).

```sh
v++ -fPIC -c square.cpp
```

On Linux, `v++` makes nearly the same kind of code by default, because programs can also be loaded [anywhere](pie.md). Your library may therefore link without the option. Add it all the same: code for a program is allowed to assume that nobody replaces its functions, and that isn't true for a library.

`-fno-pic` turns it off. An object like that can't go in a shared library:

```console
$ v++ -shared -fno-pic counter.cpp -o libcounter.so
v++: error: counter.cpp:(.text+0x6): relocation 2 against counter cannot be used in a shared object; recompile with -fPIC
```

`-fpic` and `-fPIC` make the same code on x86-64. On some other processors, the lowercase one is smaller and has a size limit.
