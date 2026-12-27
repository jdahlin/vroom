# The C++ library in vcc's own sources

vcc uses the header-only, non-allocating, non-throwing part of the C++ library.  `vtest --check std-headers` enforces the
list below.

## Constraints

What stays banned, and why:

- **Allocation.**  Memory belongs to regions that are reset in one go.  A
  job fails by longjmp through `vjob_fail`/`VBUG`, which skips
  destructors.  No `std::vector`, `std::string`, `std::function`, smart
  pointers, iostreams, `std::pmr`, or `std::stable_sort` (it allocates a
  buffer, see below).
- **No exceptions** (`-fno-exceptions`).
- **The same output on every host.**  libc++ and libstdc++ differ in
  `unordered_map` iteration order and in `std::sort`'s order of equal
  elements.  A sort must therefore have a total order on its keys.
- **SIMD over-read contracts.**  Strings handed to `vintern*` and
  `lex_file_get` must be readable 16 bytes past their end.  `std::string`
  and `std::string_view` say nothing about that.
- **No C++ library at run time.**  vcc links with the C driver, so no `-lstdc++` and no `-lc++`.  Any out-of-line library
  symbol is a link error, which is a useful backstop to the lint.

## Allowlist, ranked by benefit/cost

1. `<utility>`: moves without the cast, `exchange`, `swap`.  It is free,
   and v++ handles it.
2. `<bit>`: typed bit scans with a defined zero case.  It is free, and v++
   handles it.
3. `<type_traits>`, `<concepts>`: the first templates will want them.  They
   have no run-time cost.  v++ parses them, but its mangler still refuses
   constrained specializations.
4. `<limits>`: for templates only.
5. `<initializer_list>`: the language support of braced lists.
6. `<cstdint>`, `<cstddef>`: allowed for C++ files.  The C headers stay the
   norm.
7. `<algorithm>`: `std::sort` **with a comparator** and a total order,
   `min`/`max`/`clamp`, searches, and the `std::ranges` algorithms
   (`any_of`, `find_if`, ...).  No `stable_sort`.  `<algorithm>` and
   `<concepts>` bring `std::forward_iterator` and `std::ranges::forward_range`
   (checked 2026-12-04 with libc++, libstdc++ and clang), so `<iterator>` is
   not allowed: it would add nothing and invite stream and inserter
   iterators, which `vtest --check std-headers` bans by name (`istream_iterator`,
   `ostream_iterator`, the `*buf_iterator`s, `back_inserter` and kin).
8. `<array>`: a fixed table that carries its size.
9. `<atomic>`: `std::atomic`/`std::atomic_ref` **of lock-free sizes only**.
   It is the same memory model as today, and it is the largest C-side
   benefit once code moves to C++.
10. `<source_location>`: the calling file and line as a default argument
    (the syntax views' checks), in place of `__builtin_FILE`/`__builtin_LINE`.
    It is all compile-time, and v++ handles it against libc++.
11. `<optional>`: a value or nothing, stored in place, in place of a
    sentinel or an out-parameter with a bool.  Use `*`, `has_value` and
    `value_or`: `value()` throws `bad_optional_access`, which under
    `-fno-exceptions` is an abort (clang -O2 leaves no undefined symbol
    for the others).  v++ compiles it against libc++.

12. `<ranges>`: the views (`reverse`, `zip`, `enumerate`, `transform`,
    `filter`, ...) in place of index loops.  Views are lazy and allocate
    nothing.  Allowed 2026-12-21, when the front end stopped being compiled
    by vcc's own v++ (the `cplusplus-check` target is gone): v++ still refuses
    libc++'s `<ranges>` (`[temp.mem]`, a constrained `auto` constructor
    parameter in `__ranges/subrange.h`).

13. `<string_view>`: a view of text that someone else owns (names from the
    identifier table, keys of `constexpr` tables).  It never allocates.
    `at`, `substr` and `copy` throw, which needs the C++ library at the
    link: use `operator[]`, `find`, `starts_with`, `remove_prefix`.  Include
    it where it is used: Apple's libc++ only declares it elsewhere.

14. `<variant>`: a value that is one of several kinds
    (`sema2/lower/symbol-name.h`: Itanium's mangler or Microsoft's).  It
    never allocates.  `std::get` and `visit` throw `bad_variant_access`,
    which needs the C++ library at the link: use `get_if`.

C++23's `std::byteswap` (in `<bit>`) replaces `__builtin_bswap*`; v++
compiles it against libc++.  Not allowed yet: `<span>` (v++ parses it
since 2026-12; `CheckedSpan` checks its index, span does not),
`<expected>` (v++ parses it; sema2 found no use, doc/PLAN-sema2.md
"Standard library facilities"), `<numeric>` (nothing uses it, though it
would be harmless).

Banned: `<vector>`, `<string>`, `<map>`, `<set>`,
`<unordered_*>`, `<memory>`, `<functional>`, `<iostream>` and the streams, `<regex>`, `<filesystem>`, `<thread>`, `<mutex>`, `<chrono>`,
`<coroutine>`, `<stdexcept>`, and `<cstdio>`-style wrappers of C
headers (use `<stdio.h>`).

## Enforcement

`vtest --check std-headers` fails on any `#include <name>` without a `.` (a C++
library header) in `src/` that is not in its `ALLOWED`.  It exempts
`src/test/`, `src/headers/`, `src/runtime/`, and the host-only developer
tool that links clang and is never linked into vcc: `src/tools/clang-builtins/`
(the `.td` reader, `<regex>`, `<filesystem>`).  It also exempts `src/bin/vbuild/`, the
ninja-compatible build runner (PLAN-build.md): a program of its own that links
the compiler in and uses the library's containers and threads; none of its
files is linked into a vcc tool.  `src/ci-tests.cmake` runs it.
The front end's `-nostdinc++` gave way to it.  The link with the C driver
catches what the lint cannot see: an out-of-line library symbol, such as
libc++'s plain `std::sort` or a 16-byte atomic.
