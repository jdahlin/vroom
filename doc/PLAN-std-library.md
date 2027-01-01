# A C++ standard library of our own

Status (2027-01-01): a proposal; nothing is built.  Steps SL0 to SL9 get an issue each when the owner has agreed to the plan.

**Goal** (the owner, 2027-01-01): headers that replace libc++'s, made to compile fast, as FTLC's are.  They follow the
standard; where it leaves a choice, we take the fast one.  Common things may move into the compiler, as extensions
the headers use.

## Why: what was measured

index-cpp is one C++17 file of 66,000 lines.  "Minimal" is a throwaway library of 492 lines with only what index-cpp
calls, so it is a **ceiling**, not a forecast.  User-mode instructions, one core, libc++ 23 and libstdc++ 15:

| index-cpp | libstdc++ | libc++ | minimal | minimal / libc++ |
|---|---|---|---|---|
| front end | 16.6 G | 15.2 G | 3.5 G | 0.23 |
| `-O0 -c` | 29.8 G | 31.8 G | 10.0 G | 0.31 |
| `-O2 -c` | 47.3 G | 49.5 G | 28.6 G | 0.58 |

Headers alone, `-std=c++20 -O0 -c` and an empty `main`:

| | libc++: files | time | libstdc++: files | time |
|---|---|---|---|---|
| no header | 0 | 1.7 ms | 0 | 1.8 ms |
| `<type_traits>` | 128 | 7 ms | 15 | 7 ms |
| `<vector>` | 376 | 43 ms | 78 | 49 ms |
| `<string>` | 359 | 47 ms | 157 | 72 ms |
| `<algorithm>` | 558 | 56 ms | 99 | 37 ms |
| `<iostream>` | 475 | 72 ms | 217 | 66 ms |
| `<chrono>` | 610 | 120 ms | 268 | 182 ms |
| seven common ones together | 662 | 108 ms | 286 | 117 ms |

What follows from this and the experiments on `hack/fast-sema`:

1. **Flat files alone are not the gain.**  The seven headers of libc++ as one preprocessed file, without includes, macros or
   comments, take 1,110 M instructions instead of 1,298 M: 15 % less.  The minimal library's take 242 M.
   It is the number of declarations that counts.
2. **Large files gain by shorter template chains.**  Reading the headers is about a tenth of index-cpp's front end; the
   rest is instantiation, which no image or precompiled header removes.  Flat `unique_ptr`, `vector`, `allocator` and
   `type_traits` in libstdc++'s place saved 32 % of it.
3. **Small files gain by not reading headers.**  An image of analysed headers took a small file from 118 to 18 ms and
   index-cpp from 3.77 to 3.57 s.  So the library and the image are both needed, for different projects.
4. **Projects differ.**  The same flat headers saved 7.7 % of the front end on LLVM files, 5.0 % on ada and 0.3 % on
   harfbuzz, which hardly uses the library.  index-cpp flatters this work; it is never the only measure.

Stockfish spends 85 % (libc++) to 88 % (libstdc++) of its front-end instructions above the last `#include` of its files;
that counts its own headers too.

## What it is

A third library, chosen with `-stdlib=vroom`.  The default does not change until SL9.

### Performance decides

For each cost, in this order: do not do it at all; do less of it; do it faster.  The place for that is the header, an
extension that the header names, or the compiler itself, whichever gives most; usually it is a combination.  So a header is
measured when it is written (front end and `-O0 -c`, against libc++ and libstdc++), and a declaration that is slower to read
than it should be is a fault of the compiler to look into, not something to live with.

### For vroom alone

The library is designed for `v++` and nothing else.  Portability to another compiler, compatibility with older versions of
the headers, compiler `#ifdef`s and feature checks are not goals, and none are written.  What is expensive in C++ becomes an
extension that the headers name directly, and the compiler does it itself.

### Binary interface: our own
Decided by the owner, 2027-01-01: everything is in an inline namespace of ours (`std::__v1`), with our own layouts and our own run-time library.
A call into an object built with libc++ that passes a `std::string` then fails to link, instead of crashing.  (A `std` type that is only
returned, or a member of a class, is not in the symbol's name and is not caught.)

- Layout decides how short the chains can be, and libc++'s is fixed by its 1,972 exported symbols.  Keeping it would
  tie us to its `string`, its streams and its locales.
- The cost: every C++ library of a program must be built with ours.  vcpkg builds them from source, so our projects can
  do it.  A prebuilt C++ library with `std` types in its interface can't be used; C libraries can.
- `type_info`, `exception`, `bad_alloc`, `bad_cast` and the others that the Itanium ABI's run time makes or catches stay
  outside the inline namespace, as in libc++.  libc++abi can therefore serve until SL8.

### Shape of the headers
- **Few files.**  A public header is a few lines that include one to three internal ones; `<vector>` opens at most
  ten files, not 376.  No file exists only to forward.
- **The core includes no libc header.**  It names the few C functions it needs through builtins.  Only `<cstdio>`
  and its kind include libc's own.  So the core is the same on every system, and one image of it serves all.
- **One template layer per operation.**  `vector::push_back` constructs in place; it doesn't go through
  `allocator_traits`, `construct_at` and a guard class when the allocator is the standard one.
- **Code that does not depend on `T` is not in a template**, and large or cold code is in the run-time library: growth
  errors, `to_chars`, `format`'s parser, number output, the tree's rebalancing.
- **Constraints on builtins, `if constexpr` and `requires`**, never `enable_if` chains or tag dispatch.
- **Editions C++17 to C++26 in one text.**  C++11 and C++14 are an error that names `-stdlib=libc++`.
- No comments for users of the library in the headers' hot files; the reasons go in the directory's README.

### What the standard leaves open

| Freedom | Paragraph | What we do with it |
|---|---|---|
| a header may include others | `[res.on.headers]/1` | one image with the whole library is conforming: a name from another header may be visible |
| a header gives only its synopsis | `[res.on.headers]/1` | `<vector>` brings no `<algorithm>` |
| the address of a library function may not be taken, but for addressable ones | `[namespace.std]/6` | functions can be builtins with no body |
| traits may not be specialized by a program | `[meta.rqmts]/4` | the compiler answers them without an instantiation |
| members may have other signatures, if each call behaves the same | `[member.functions]/2` | overloads merged or split, whichever is cheaper |
| `noexcept` may be added | `[res.on.exception.handling]/5` | no unwinding paths where nothing throws |
| any class may have a base with a reserved name | `[derivation]/1` | parts that do not depend on `T` are in a plain base class |
| iterators of containers are implementation-defined | `[vector.overview]` | one iterator template for all contiguous containers |

And what it does **not** leave open, where a fast library is tempted:
- a program may specialize `std::allocator` and other class templates for its own types (`[namespace.std]/2`), so the
  short path is taken only for the primary template;
- `constexpr` may not be added (`[constexpr.functions]/1`), nor default arguments to non-members (`[global.functions]/3`);
- a user's allocator has its `construct` and `destroy` called, and the exception guarantees hold;
- types with different names are different types (`[derivation]/3`).

### Extensions in the compiler
An extension is a builtin that the headers call, or a shape of class that the compiler recognizes in any system header (a
trait with one base and no members).  The conditions:

1. it is measured as a gain on a real project, after the plain C++ version is as short as it can be;
2. a program can't tell it from that plain version, which stays in the header behind one macro.  The test suites run
   both ways, and clang can then compile the headers by hand as a second opinion;
3. it is a general operation on types or ranges, not "a `vector`".  A container built into the compiler is ruled out:
   the chain can be shortened in C++, and its rules are too many to write twice.

Most trait builtins exist (`__is_constructible`, `__remove_cvref`, `__make_signed`, ...), and calls of `std::move` and
`std::forward` are already replaced in `sema/rules/expression/library-identity.cpp`.  Candidates, in the order to try:

| Candidate | Replaces |
|---|---|
| a trait class answered as its base (`is_same<A, B>` is `true_type`) | an instantiated class per question; a prototype saved 2.2 % on index-cpp, 1.1 % on LLVM |
| move a range to new storage and end the old objects' lives | the loops and guards of growth, in `vector`, `deque`, `string`, `function` |
| destroy a range | a function per element type |
| invoke, and its result and `noexcept` | `invoke_result`'s overloads, under `function`, `bind`, `visit` and the ranges |
| store and get the Nth of a pack | `tuple`'s recursion: `_Head_base`, `get`, `_M_head` |
| dispatch on `variant`'s index | `visit`'s tables of functions |

### Includes that programs forgot
index-cpp does not compile with libc++: it uses `ostringstream` and never includes `<sstream>`, which libstdc++ happens to
bring.  Lean headers will meet this often.  The program is at fault, but it has to build:
- the error names the header to include;
- with the image, names of the whole library can be visible at no cost.  Whether they are is a question for the owner (below).

## How it is written
As in [PLAN-own-toolchain.md](PLAN-own-toolchain.md): from the standard, citing `[label]/paragraph`, and not from libc++'s,
libstdc++'s or FTLC's source.  The patched copies of libstdc++'s headers in the experiments are under its licence and
**do not enter the tree**; neither does the minimal library.  Both are evidence only.

A header that is not written is an error that says so.  It never falls back to libc++, whose types are others.

It lives in `src/headers/cxx/` (headers) and `src/runtime/cxx/` (run time).  These are for users' programs, so the ban on
allocation and on the C++ library in vroom's own sources does not apply; the checks exempt both directories already.

For scale: libc++'s top-level headers are 88,507 lines, and FTLC's library, without its C part, is 46,239.

## Steps

Each header is finished whole: every member, every edition from C++17, every test of it.

| Step | What | Done when |
|---|---|---|
| SL0 | **The measure**: `-stdlib=vroom`, an empty library, and `vtest std-library`, which runs libc++'s own tests (the `llvm-tests` port has them) against our headers by directory.  Instructions of index-cpp, LLVM, ada, harfbuzz and Stockfish recorded for libc++ | the suite runs and says "not written" for everything |
| SL1 | **Core**: `<type_traits>`, `<concepts>`, `<utility>`, `<tuple>`, `<compare>`, `<initializer_list>`, `<new>`, `<limits>`, `<bit>`, the C headers' `<c...>` | libc++'s tests of them pass; `<type_traits>` alone under 3 ms |
| SL2 | **Memory and values**: `<memory>`, `<optional>`, `<variant>`, `<expected>`, `<any>`, `<functional>`, `<atomic>`, `<exception>`, `<stdexcept>` | the same |
| SL3 | **Sequences**: `<iterator>`, `<vector>`, `<string>`, `<string_view>`, `<array>`, `<span>`, `<deque>`, `<list>`, `<algorithm>`, `<numeric>` | the same; seven-header file under 30 ms; **the decision point below** |
| SL4 | **Associative**: `<map>`, `<set>`, `<unordered_*>`, the adaptors, `<bitset>` | index-cpp's containers all ours |
| SL5 | **Threads and time**: `<mutex>`, `<thread>`, `<condition_variable>`, `<future>`, `<chrono>` without time zones | Stockfish needs only streams |
| SL6 | **Text**: `<charconv>`, `<locale>`, the streams, `<format>`, `<print>` | index-cpp and Stockfish build, run and pass their tests |
| SL7 | **The image**: the library analysed when vroom is built, mapped at the first `#include` | a file that includes seven headers compiles in under 10 ms |
| SL8 | **The rest**: `<ranges>` views, `<filesystem>`, `<random>`, `<regex>`, `<coroutine>`, time zones, `import std`; our own C++ ABI run time in libc++abi's place | LLVM, Skia and V8 build with it and pass their tests |
| SL9 | **The default** where nothing prebuilt is in the way | the owner decides |

SL4 and SL5 are independent of each other.  SL7 needs SI1 to SI3 of the image plan (`doc/PLAN-std-image.md` on
`hack/fast-sema`), and can start when SL1 is done.  Its hardest step, SI8 (hiding what was not included), is not
needed for conformance here.  Extensions are tried within the step whose header wants them.

**Decision point after SL3.**  A full library costs more than the minimal one: allocators, `constexpr`, exception guarantees.
What is still missing then is taken from libc++ in a copy of index-cpp cut down to what SL1 to SL3 cover.  If the front end takes
more than half of libc++'s instructions there, or LLVM's files gain under 5 %, the work stops and the reasons are written here.

## Tests
- **libc++'s suite**, from the port, at `-O0` and `-O2`, hardened and not, in every edition from C++17.  Tests of its internals
  (`libcxx/test/libcxx`) do not apply.  A failure is fixed or has an issue.
- **A logging type** that records each construction, move and destruction and throws at each point in turn, for every container.
- **Extensions on and off**: the same results.
- **Real programs**: a port is built with `-stdlib=vroom` and runs its own tests.
- **Speed of the program**: index-cpp and Stockfish may not get slower than with libc++.
- **Compile speed**: the instructions of every header alone are recorded, so a header that grows is seen.

## Risks
- **Size.**  The streams, locales, `format` and `chrono` are most of the work and little of the gain.  The order above puts the
  gain first, but the library is of use to a whole program only after SL6.
- **Two libraries in one process.**  A plugin or a prebuilt library may bring libc++ along.  The inline namespace keeps them
  apart, but for the types outside it, where two `type_info`s must still compare equal by name.
- **Code written for libc++ or libstdc++**: tests of `_LIBCPP_VERSION` and `__GLIBCXX__`, forward declarations of `std` names.
  We define neither macro; each project that minds gets a look.
- **Debuggers**: gdb's and lldb's printers know the other two libraries.  Ours needs its own.
- **The back end is next.**  With the minimal library, 65 % of index-cpp's `-O0` instructions come after the front end.

## For the owner to decide
1. **C++17 as the oldest edition?**  Proposed: yes; C++11 and C++14 would bring back the old forms of every constraint.
2. **May a program see names it did not include** once there is an image?  Proposed: yes, with a warning that names the
   missing header.  It is conforming, and it builds programs like index-cpp; the warning keeps them portable.  The danger is a program with
   `using namespace std` and a name of its own such as `size` or `byte`, which becomes ambiguous; there the name that was not
   included has to lose.
