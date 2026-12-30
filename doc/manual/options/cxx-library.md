# C++ library: `-stdlib`

`-stdlib` chooses between the two C++ standard libraries, if you have both installed.

```sh
v++ -stdlib=libc++ hello.cpp -o hello
```

On Linux, `v++` uses GCC's `libstdc++` by default. `libc++` comes from the LLVM project and is what macOS uses. `-stdlib=platform` means the default of the system.

Use the same library for everything you link together. A `std::string` from one isn't a `std::string` to the other, and a mix gives `undefined symbol` errors.

vroom has no C++ library of its own. If `<iostream>` isn't found, install one: on Debian and Ubuntu, `libstdc++-15-dev` or `libc++-dev`.
