# runtime/cxx: the compiled part of the C++ library

`libv++.a`, which `v++ -stdlib=vroom` links: what the headers of `headers/cxx/` declare and do not define.  `v++` itself
compiles it, in C++23 (`cmake/runtime.cmake`).

- It has what no program should compile again: the code of a throw, `string`'s larger members for `char` and `wchar_t`,
  the conversions of numbers.
- Programs of every edition link it, so a class has the same members in each, and a virtual function is never under `#if`.
- `new`, `exception` and what the language itself throws with are libc++abi's (`doc/PLAN-std-library.md`, "The rest").
