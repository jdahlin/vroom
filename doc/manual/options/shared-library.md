# Make a shared library: `-shared`

`-shared` links the objects into a library that programs load when they start.

```sh
v++ -O2 -fPIC -shared square.cpp -o libsquare.so
v++ main.cpp -L . -lsquare -o main
```

Compile everything that goes into it with [`-fPIC`](position-independent-code.md). [`-fvisibility=hidden`](visibility.md) keeps functions that are only for the library itself from being visible outside.

`-Wl,-soname,libsquare.so.1` gives the library a version that programs remember. You can then install an incompatible version 2 beside it.

On macOS, use `-dynamiclib`; see [Linking on macOS](macos-linking.md).
