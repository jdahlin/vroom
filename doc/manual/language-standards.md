# Language standards

`v++` compiles C++20 unless you ask for something else with [`-std`](options/language-standard.md). It also takes the older and newer editions of C++, and C from C89 to C23. When your code uses something that's missing, you should get an error. The exceptions that are known are among the [issues labeled `bug`](https://github.com/jdahlin/vroom/issues?q=is%3Aopen+label%3Abug).

## C++

The features you're likely to use from C++11, C++14, and C++17 all work.

C++20 works except for header units, which are modules made from a header:

```cpp
import <vector>;  // error
```

[Modules](options/modules.md) that you write yourself work, and so do concepts, coroutines, `<=>`, ranges, and `std::format`.

In C++23, `import std` is missing. Explicit object parameters, `if consteval`, `[[assume]]`, `std::expected`, `std::print`, and `std::generator` are examples of what works.

C++26 is new, and `v++` has part of it:

| Works | Gives an error |
| --- | --- |
| indexing a pack, `t...[0]` | contracts, `pre(x > 0)` |
| a pack in a structured binding, `auto [...x] = s` | reflection, `^^int` |
| `= delete("reason")` | expansion statements, `template for` |
| `_` as a name you can use again | a structured binding as a condition, `if (auto [a, b] = f())` |
| placement `new` in constant expressions | |
| `#embed` | |

clang 23 doesn't have contracts or reflection either.

### Older editions

With `-std=c++17` or older, `v++` mostly applies the rules of C++20. Code that was valid in the old edition nearly always compiles. It works less well the other way: `v++` can accept something that the edition you asked for doesn't allow. If your project has to compile with an old compiler, test it with that compiler too.

### The standard library

vroom has no C++ library of its own. It uses the one on your system, so what's in `std` depends on what you've installed. The headers of libstdc++ 15 and libc++ 23 compile in every edition from C++17 to C++26.

## C

C89, C99, C11, C17, and C23 work, with most of GCC's extensions, such as statement expressions and `__int128`. Remember [`-x c`](options/input-language.md), because `v++` reads a `.c` file as C++.

These give an error:

- decimal floating-point types, such as `_Decimal64`
- the types `_Float32`, `_Float64`, and `_Float128`; `__float128` works
- declaring the same `struct` twice in one scope, which C23 allows
- functions inside functions, an extension of GCC's
- blocks, an extension of clang's

## Rust

`v++` also compiles some Rust, as an [experiment](options/rust.md).
