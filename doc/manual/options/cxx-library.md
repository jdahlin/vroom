# C++ library: `-stdlib`

`-stdlib` chooses the C++ standard library.

```sh
v++ -stdlib=libc++ hello.cpp -o hello
```

On Linux, `v++` uses GCC's `libstdc++` by default. `libc++` comes from the LLVM project and is what macOS uses. `-stdlib=platform` means the default of the system.

Use the same library for everything you link together. A `std::string` from one isn't a `std::string` to the other, and a mix gives `undefined symbol` errors.

If `<iostream>` isn't found, install a library: on Debian and Ubuntu, `libstdc++-15-dev` or `libc++-dev`.

## vroom's own library

`-stdlib=vroom` takes the headers that come with vroom. They're written to compile fast, and they follow the standard. They aren't finished: a header that isn't there yet gives an error, and the library has no stable binary interface. It works on Linux, and a program links with `libc++abi`, so install `libc++abi-dev`.

What it has so far: `<compare>`, `<exception>`, `<initializer_list>`, `<new>`, `<stdexcept>`, `<string>`, `<string_view>`, `<tuple>`, `<type_traits>`, `<typeinfo>`, `<utility>` and `<vector>` without `vector<bool>`.
