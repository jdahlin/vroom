# Without the system's headers: `-nostdinc`

`-nostdinc` stops `v++` from looking for headers in the standard places. You then say where all of them are with [`-I`](include-directories.md) or `-isystem`. Kernels do this, and so do projects that bring their own C library.

| Option | Leaves out |
| --- | --- |
| `-nostdinc` | everything |
| `-nostdlibinc` | the system's and the C++ library's, but keeps the compiler's own, such as `<stddef.h>` |
| `-nostdinc++` | the C++ library's |
| `-nobuiltininc` | the compiler's own |

To use another build of the C++ library, combine two of them:

```sh
v++ -nostdinc++ -isystem /opt/libcxx/include/c++/v1 -c main.cpp
```

`-stdlib++-isystem DIR` does both in one. When you link, you also need [`-nostdlib++`](nostdlib.md) and the library itself.
