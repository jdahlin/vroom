# Linking on macOS: `-framework`, `-dynamiclib`, and `-bundle`

These options only apply when you compile for macOS.

`-framework NAME` links a framework, and `-F DIR` says where to look for ones that aren't Apple's:

```sh
v++ main.cpp -framework CoreFoundation -o main
```

`-dynamiclib` makes a shared library, and `-bundle` makes a plugin that a program loads while it runs. A library carries its own location in it, which you set with `-install_name`:

```sh
v++ -dynamiclib square.cpp -install_name @rpath/libsquare.dylib -o libsquare.dylib
```

| Option | Effect |
| --- | --- |
| `-current_version N`, `-compatibility_version N` | sets the library's version |
| `-rpath DIR` | adds a directory to look for libraries in |
| `-exported_symbols_list FILE` | shows only the symbols in `FILE` |
| `-unexported_symbols_list FILE` | hides the symbols in `FILE` |
| `-bundle_loader PROGRAM` | checks a plugin against the program that loads it |
| `-undefined dynamic_lookup` | leaves missing symbols until the library is loaded |
| `-Wl,-stack_size,SIZE` | sets the size of the main thread's stack, in hexadecimal |
| `-dead_strip` | accepted, but removes nothing yet |

You need Apple's SDK, which comes with Xcode or its command-line tools. `v++` looks for it in the usual places, or where `-isysroot` says.
