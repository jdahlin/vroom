# The freestanding C++ library in vcc's own sources

2026-11-29.  vcc was written without the C++ standard library.  The decision
now is to allow its header-only, non-allocating, non-throwing part.  This
note covers what each candidate header would replace in `src/`, what it
costs, and whether vcc's own C++ front end compiles it.  It ends with the
allowlist that `vtest --check std-headers` enforces.  The costs that matter are
memory, the concurrency model and start-up time.  Compile time matters
little and is reported only for completeness.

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
- **No C++ library at run time.**  vcc links with the C driver (`VCC_LINK =
  $(HOST_CC)`, so no `-lstdc++` and no `-lc++`).  Any out-of-line library
  symbol is a link error, which is a useful backstop to the lint.
- **Self-hosting.**  Every allowed header is one that `frontend/cplusplus`
  must eventually compile.

## Where std can go: C++-only code

All of `src/` except `frontend/cplusplus/` still compiles as C11 with
`VCC_LANG=c`.  The self-build (`make self`, `SELF_LANG ?= c`) also builds
vcc as C, and that build leaves the C++ front end out.  A C++ header in a
file that still builds as C breaks that build, unless it sits behind
`#ifdef __cplusplus` with a C twin, which helps nobody.  So:

- **Today, std goes only in C++-only code**: `frontend/cplusplus/` (132 k
  lines, including `lower/`) and new C++ code.
- The C code's hand-written helpers are counted below as the future benefit
  once a module stops being C.  They are not migration targets now.

(`VCC_LANG=c` is broken on main independently of this work.  At 17e9861ee
it stops at `port/file.h:99` and `ld/objcopy.cpp:215` (`-Wcast-qual`),
`server/dispatch.cpp:296`, `vir/register-allocation-print.cpp:17`
(`-Wformat-signedness`) and `frontend/c/builtins-atomic.cpp:135-150`
(undeclared `args`).  It needs its own fix.)

## What each header would replace

Counts are over `src/`, without `test/`, `runtime/` and `headers/`.
"C++ only" means `frontend/cplusplus/`.

| Header | Replaces | C++ only | Still C (future) |
|---|---|---|---|
| `<utility>` | `static_cast<T &&>(x)` as a move; swap/exchange by hand | **26** moves (e.g. `expression/closure-type.cpp:45`, `sema/instantiation.cpp:1758`, `lexer/source-files.cpp:193`) | none (C has no moves) |
| `<bit>` | `__builtin_ctz/clz/popcount` | **3** in `lexer/simd-search.h:131,168,239`; the other 43 hits are *names* of builtins the analysis handles, not uses | 113 uses, e.g. `include/common/format.h:33`, `text-buffer.h:102,135`, `softfloat.h:533` |
| `<bit>` (C++23) | `__builtin_bswap*` (`std::byteswap`) | 0 | 10, e.g. `include/common/bytes.h:27-29` |
| `<algorithm>` | `qsort` through `void *`; `umin`/`umax` helpers | **1** qsort, `template/declared-templates.cpp:743` | 37 qsort sites (e.g. `vir/loops.cpp:96`, `codegen/unit-emit.cpp:698`, `ld/section-placement.cpp:117`, `platform/win/pe-layout.cpp:215`); `arch/a64/codegen/opt.cpp:783,787` |
| `<atomic>` | `_Atomic`, `__atomic_*`, `<stdatomic.h>` | 0 uses (the 86 hits are the analysis of `_Atomic(T)`) | 224 `_Atomic`, 226 `__atomic_`, 23 `<stdatomic.h>`; e.g. `port/task.cpp`, `ld/global-symbols.cpp:31,38` |
| `<limits>` | `UINT32_MAX` and the like | 114 macro uses, all on concrete types (e.g. `lower/vtables.cpp:294`) | 576 |
| `<type_traits>`, `<concepts>` | hand-written traits | 0: the front end has one class template (`scoped_value`, `cplusplus-internal.h:289`) and no traits; the 332 hits are the analysis of `std::is_same` and the like | 0 |
| `<span>` | pointer + length pairs | 47 functions (`const T *p, size_t n`), almost all `const char *` + length, which is a string view and not a span (`intro/diagnostics.cpp:64,210`) | 314 |
| `<array>` | `T a[N]` with `sizeof a / sizeof a[0]` | few; the arrays are tables indexed by enums | 32 count idioms |
| `<initializer_list>`, `<cstdint>`, `<cstddef>` | the language support of braced lists; `<stdint.h>`/`<stddef.h>` | 0 (C headers are used and stay) | 0 |

The benefit in C++-only code today is small and concentrated: 26 moves, 3
bit scans and 1 sort.  The large numbers are in C code (113 bit builtins,
37 qsorts, about 470 atomic uses).  They become reachable module by module
as code turns into C++ (memory "typed C++, not C").

## Costs

Measured on x86-64 Debian 13, clang 23, libc++ 23 and libstdc++ 15,
`-std=gnu++20 -fno-exceptions -fno-rtti`.  Each TU includes only that header
plus `int main()`.

| Header | lines -E libc++ / libstdc++ | -fsyntax-only s (libc++ / libstdc++) | static ctors | undefined symbols at -O2 |
|---|---|---|---|---|
| `<initializer_list>` | 48 / 87 | 0.01 / 0.01 | 0 | 0 |
| `<cstdint>` | 130 / 172 | 0.01 / 0.01 | 0 | 0 |
| `<cstddef>` | 146 / 158 | 0.02 / 0.01 | 0 | 0 |
| `<limits>` | 519 / 1132 | 0.04 / 0.03 | 0 | 0 |
| `<bit>` | 853 / 3131 | 0.03 / 0.04 | 0 | 0 |
| `<concepts>` | 1145 / 2437 | 0.02 / 0.02 | 0 | 0 |
| `<type_traits>` | 1511 / 2169 | 0.02 / 0.02 | 0 | 0 |
| `<utility>` | 2846 / 4585 | 0.06 / 0.04 | 0 | 0 |
| `<numeric>` | 3790 / 6904 | 0.05 / 0.04 | 0 | 0 |
| `<span>` | 4433 / 11708 | 0.08 / 0.10 | 0 | 0 |
| `<atomic>` | 5798 / 7794 | 0.13 / 0.15 | 0 | 0 |
| `<array>` | 8359 / 9829 | 0.18 / 0.15 | 0 | 0 |
| `<algorithm>` | 22525 / 20816 | 0.38 / 0.15 | 0 | 0 |
| for comparison: `<iostream>` | 23514 / 29505 | 0.36 / 0.19 | libstdc++: `ios_base::Init` (start-up) | 1 |

The front end is one unity TU, so a header is paid once and the compile
cost is noise.  `make -C src vcc` and `make -C src cplusplus-check` pass with
`<utility>`, `<bit>` and `<algorithm>` in the front end.  They also pass with
`-std=gnu++23`.

### Memory, concurrency and start-up: what uses pull in

None of the candidate headers has a static constructor.  `<iostream>` in
libstdc++ has one (`std::ios_base::Init`, run at start-up for every TU that
includes it), which is one more reason it stays out.  The real costs show up
in what particular *uses* emit (`nm -u` of a TU that uses them).  Both
libraries were checked at `-O0` and `-O2`:

| Use | libc++ | libstdc++ | Verdict |
|---|---|---|---|
| `std::sort(p, p + n)` on `unsigned` | **`std::__1::__sort<__less<unsigned>, unsigned *>`, an extern template in libc++.so** | inline | Always pass a comparator: a lambda is instantiated inline in both |
| `std::sort(..., lambda)` | inline | inline (`memmove`) | ok |
| `std::stable_sort` | `operator new(nothrow)`, `operator delete` | the same | **banned**: allocates its buffer behind the region allocator's back |
| `std::atomic<uint64_t>` | inline `lock xadd` / `ldadd` | inline | ok; the memory orders map one to one onto the `__atomic_*` builtins vcc uses now |
| `std::atomic<16-byte struct>` | `__atomic_load_16` (libatomic, possibly a lock) | the same | only lock-free sizes; `static_assert(std::atomic<T>::is_always_lock_free)` |
| `std::array::operator[]`, `std::span::operator[]`, `std::min`, `atomic::load` at `-O0` | inline | **`std::__glibcxx_assert_fail`** (libstdc++ 15 turns on `_GLIBCXX_ASSERTIONS` when not optimizing) | `CPLUSPLUS_FLAGS` defines `_GLIBCXX_NO_ASSERTIONS` |
| `std::countr_zero`, `popcount`, `bit_width` | inline | inline | ok; after an `if (m)` the defined zero case costs nothing |
| `std::move`, `swap`, `exchange` | inline | inline | ok |

On concurrency, `std::atomic<T>` gives the same C++ memory model that
`_Atomic` and `__atomic_*` give vcc today.  Nothing changes as long as only
lock-free sizes are used.  `std::atomic_ref` (C++20) fits the existing
pattern of plain fields updated atomically in places
(`ld/global-symbols.cpp:31`), with the same rule.  vcc's own thread pool
(`port/task.h`) stays: `<thread>`, `<mutex>` and `<condition_variable>`
allocate or bring their own scheduling, and are not candidates.

### Host-identical output

- `std::sort` is not stable, and libc++ and libstdc++ order equal elements
  differently.  Either sort on a key that is a total order (the one migrated
  site sorts distinct-or-equal `uint32_t`, so it is fine), or break ties on
  an index.  No `std::stable_sort` (it allocates).  qsort is not stable
  either, so a C qsort site that is host-identical today stays so as a
  `std::sort` with the same comparator.
- Everything else in the allowlist is deterministic.

### vcc's own C++ front end on these headers

`v++ -x c++ -std=gnu++20 -fno-exceptions -fsyntax-only` was run on a TU per
header, and `v++ -c -O2` on a TU that uses each one:

| Header | libc++ -fsyntax-only | libc++ use, `-c` | libstdc++ 15 |
|---|---|---|---|
| `<type_traits>`, `<concepts>`, `<limits>`, `<cstdint>`, `<cstddef>`, `<initializer_list>`, `<numeric>` | ok | `<limits>` ok; a constrained template: *mangler does not handle* the function template specialization | all fail at `bits/c++config.h:371`: "a GNU attribute on a namespace that has an effect" (`[dcl.attr]`) |
| `<utility>` | ok | ok (`move`, `swap`, `exchange`) | same |
| `<bit>` | ok | ok | same |
| `<algorithm>` | ok | `std::sort` + lambda ok; `std::stable_sort`: **assembler error, invalid symbol redefinition** | same |
| `<atomic>` | ok | `atomic<uint64_t>` ok; `atomic<16-byte>`: refused, `__atomic_always_lock_free` with size 16 | same |
| `<array>` | ok | ok | same |
| `<span>` | ok | **refused**: `[class.friend]` friend function in `__iterator/wrap_iter.h:190` | same |
| C++23 (`std::byteswap`, `std::to_underlying`) | refused: `[dcl.enum]` "an unexpected part in an enum-head" at `limits:131` (`enum _LIBCPP_DEPRECATED_IN_CXX23 float_denorm_style`) | n/a | n/a |

So with libc++ the allowlisted headers parse, and the uses we migrate
compile.  libstdc++ is blocked by one feature (an attribute on a namespace,
`abi_tag`/`visibility` in `c++config.h`).  These are front end bugs, listed
under follow-ups.  None of them blocks the migration, because vcc is built
by clang.

### C++23

clang 23 builds the whole tree with `-std=gnu++23` (`cplusplus-check`
passes).  That would bring `std::byteswap` (the 10 `__builtin_bswap*` uses),
`std::to_underlying` and `std::unreachable`.  But vcc's C++ front end is
written against C++20 (n4861, `work/spec/cxx-spec/`), and with `-std=gnu++23` it
refuses libc++'s `<limits>`, which is the basis of most headers.  Moving to
C++23 is a separate decision: first the `[dcl.enum]` attribute fix, then
the dialect in `VCC_CXX_DIALECT`.

## Migrated (this change)

| Commit | Header | Sites | Measured |
|---|---|---|---|
| std::move | `<utility>` | 26 `static_cast<T &&>` in 8 files | cxx-run 7668/7668 (after the rebase); no C++ library symbol in `v++` |
| countr_zero | `<bit>` | `lexer/simd-search.h` x3 | `src/scripts/cxx-fe-bench.py`: **-0.088 %** instructions against the base (budget +0.5 %) |
| std::sort | `<algorithm>` | `template/declared-templates.cpp:743` | cxx-sema `--check` unchanged; cxx-run 5424/5424 |
| qsort → std::sort | `<algorithm>` | every `qsort` (41) and the `bsearch` beside them (5) in 35 files, typed comparators | `src/scripts/vcc-same.py`: outputs identical; two comparators break ties by fill order, as glibc's stable qsort did |
| std::size | `<array>` | 60 `sizeof a / sizeof a[0]` in 30 files | `src/scripts/vcc-same.py`: outputs identical |
| has_single_bit | `<bit>` | 33 `x & (x - 1)` (`std::popcount(x) > 1` where 0 passes) | `src/scripts/vcc-same.py`: outputs identical |

`.clang-tidy`'s `custom-sort-has-comparator` keeps it so: `std::sort` without
a comparator, or with `std::less`/`std::ranges::less`, and `std::ranges::sort`
without one, are what libc++ instantiates in its library.

Left alone, and why:

- **`UINT32_MAX` and similar in the front end (114).**  Every use is on a
  concrete type.  `std::numeric_limits<uint32_t>::max()` is longer and says
  nothing more.  `<limits>` is for templates.
- **`scoped_value`** (`cplusplus-internal.h:289`).  It restores on scope
  exit, which `std::exchange` alone does not do.  It stays as it is.
- **The pointer + length pairs (47).**  They are `const char *` + length.
  `std::span<const char>` is the wrong name for a string, `std::string_view`
  has no over-read contract, and vcc's front end refuses `<span>`'s
  iterator.  They stay.
- **All C code.**  It still builds as C (see above).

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

C++23's `std::byteswap` (in `<bit>`) replaces `__builtin_bswap*`; v++
compiles it against libc++.  Not allowed yet: `<span>` (v++ parses it
since 2026-12; `CheckedSpan` checks its index, span does not),
`<expected>` (v++ parses it; sema2 found no use, doc/PLAN-sema2.md
"Standard library facilities"), `<numeric>` (nothing uses it, though it
would be harmless).

Banned: `<vector>`, `<string>`, `<map>`, `<set>`,
`<unordered_*>`, `<memory>`, `<functional>`, `<variant>` (not
allocating, but it wants exceptions for `bad_variant_access`), `<iostream>` and
the streams, `<regex>`, `<filesystem>`, `<thread>`, `<mutex>`, `<chrono>`,
`<coroutine>`, `<stdexcept>`, and `<cstdio>`-style wrappers of C
headers (use `<stdio.h>`).

## Enforcement

`vtest --check std-headers` fails on any `#include <name>` without a `.` (a C++
library header) in `src/` that is not in its `ALLOWED`.  It exempts
`src/test/`, `src/headers/`, `src/runtime/`, and the host-only developer
tools that link clang and are never linked into vcc: `src/tools/clang-builtins/`
(the `.td` reader, `<regex>`, `<filesystem>`) and `src/tools/refactor/`
(`vcc-rewrite`, LibTooling).  It also exempts `src/bin/vbuild/`, the
ninja-compatible build runner (PLAN-build.md): a program of its own that links
the compiler in and uses the library's containers and threads; none of its
files is linked into a vcc tool.  `src/ci-tests.cmake` runs it.
The front end's `-nostdinc++` gave way to it.  The link with the C driver
catches what the lint cannot see: an out-of-line library symbol, such as
libc++'s plain `std::sort` or a 16-byte atomic.

## Follow-ups

- vcc's C++ front end: the namespace attribute in libstdc++'s `c++config.h`
  (`[dcl.attr]`); the friend in libc++'s `wrap_iter.h` (`[class.friend]`);
  the assembler symbol redefinition on `std::stable_sort`; mangling
  constrained function template specializations; `__atomic_always_lock_free`
  with size 16; `[dcl.enum]` attributes for C++23's `<limits>`.
- Repair the `VCC_LANG=c` build (the errors listed above).
- `src/scripts/vbench.py gate` does not run on this Linux host: `inproc` finds no
  instruction count in v++'s output.  The C++ change was measured with
  `src/scripts/cxx-fe-bench.py` instead.
