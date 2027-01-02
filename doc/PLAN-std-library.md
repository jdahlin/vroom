# A C++ standard library of our own

Status (2027-01-01): index-cpp and Stockfish build and run with it; the headers that exist are listed in
`src/headers/cxx/README.md`.  The order of the work is that of the projects ("Steps").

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

A third library, chosen with `-stdlib=vroom`.  The default does not change until the owner says so.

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
  outside the inline namespace, as in libc++.  libc++abi can therefore serve for now.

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
bring.  Lean headers meet this often.  The program is at fault, but it has to build: after a compile failed, the unit is
compiled again with the headers it forgot, and `-Wmissing-include` names them (`src/vroom/forgotten-headers.h`).  A unit
with its includes pays nothing; index-cpp pays 1.2 G instructions for the first try.

## How it is written
As in [PLAN-own-toolchain.md](PLAN-own-toolchain.md): from the standard, citing `[label]/paragraph`, and not from libc++'s,
libstdc++'s or FTLC's source.  The patched copies of libstdc++'s headers in the experiments are under its licence and
**do not enter the tree**; neither does the minimal library.  Both are evidence only.

A header that is not written is an error that says so.  It never falls back to libc++, whose types are others.

It lives in `src/headers/cxx/` (headers) and `src/runtime/cxx/` (run time).  These are for users' programs, so the ban on
allocation and on the C++ library in vroom's own sources does not apply; the checks exempt both directories already.

For scale: libc++'s top-level headers are 88,507 lines, and FTLC's library, without its C part, is 46,239.

## Steps

The owner, 2027-01-01: not libc++'s tests first, but the projects: index-cpp, Stockfish, LLVM, Boost.  A header is written
when the next project needs it, and then whole.  Speed is part of each step, not a step behind them: a header that is
written is measured.

| Step | What | State |
|---|---|---|
| index-cpp | containers, algorithms, strings, streams, threads, the C headers | builds; 349 of 350 checks pass.  The last one depends on where `std::sort` puts equal elements (with `std::stable_sort` it passes) |
| Stockfish | nothing that index-cpp did not need | builds; `bench` searches the same nodes as with libc++ |
| LLVM | `<future>`, `<random>` | 3,154 of its 3,155 files compile, and `llvm-tblgen` writes the same files as with libc++; what is left: #2332 |
| Boost | `<complex>`, `<any>`, `<typeindex>`, `<charconv>`, `<memory_resource>`, `<coroutine>`, `<ranges>` and others | each of 3,611 headers (`boost/*.hpp`, `boost/*/*.hpp`) alone: in C++17 and in C++20 none fails that does not fail with libc++ too.  Its own tests, with the library: #2333 |
| Ports | a port and its dependencies built with the library, so that the projects' own tests run | #2336 |
| A tenth of libc++'s cost | extensions for what the types cost most in | #2334 |
| libc++'s tests | `vtest libcxx`: 6667 of its tests of the standard are in the tree (`src/test/libcxx`), 11,964 cases in C++17 and C++20, of which about 1,020 are `xfail`.  By area: atomics #2355, `codecvt` #2356, containers #2357, strings #2358, ranges #2359, utilities and threads #2360, numbers #2361, algorithms #2362, streams #2363, language support #2364.  Not written: `<strstream>` #2353, C++23 and later #2354 | #2335 |
| The image | the library analysed when vroom is built, mapped at the first `#include`; needs SI1 to SI3 of `doc/PLAN-std-image.md` on `hack/fast-sema` | a prototype was measured ("What an image saves") |
| The rest | written: `<format>`, `<stop_token>`, `<semaphore>`, `<latch>`, `<barrier>`, calendars and time zones, `<syncstream>`, and `<execution>` in one thread.  Not: the ranges of C++23, `import std`; our own C++ ABI run time | begun |
| The default | where nothing prebuilt is in the way | the owner decides |

### Where it stands
User instructions, one core, x86-64, C++17, commit 0f5541ee28 (libc++ 23, libstdc++ 15):

| | vroom | libc++ | libstdc++ |
|---|---|---|---|
| index-cpp, front end | 5.86 G | 15.17 G | 20.64 G |
| index-cpp, `-O0 -c` | 14.23 G | 32.45 G | 37.69 G |
| index-cpp, `-O2 -c` | 38.18 G | 57.45 G | 58.75 G |
| index-cpp, memory of `-O0 -c` | 210 MB | 398 MB | 378 MB |
| Stockfish, front end of 23 files | 12.22 G | 40.03 G | 37.91 G |
| Stockfish, instructions of `bench 16 1 10` | 20.83 G | 20.75 G | 20.13 G |

CPU time on one core, the whole compile to objects, best of two or three on a shared machine, 2027-01-01 (branch
`library/complete`; Stockfish is 23 files without its AVX2 flags; clang++ is the installed 23.1.6, with libstdc++):

| | v++, vroom | v++, libc++ | v++, libstdc++ | clang++ |
|---|---|---|---|---|
| index-cpp, `-O0` | 1.04 s | 2.66 s | 3.09 s | 8.72 s |
| index-cpp, `-O2` | 2.96 s | 4.76 s | 4.83 s | |
| Stockfish, `-O0` | 1.59 s | 4.67 s | 4.64 s | 8.84 s |
| Stockfish, `-O2` | 2.15 s | 4.68 s | 4.37 s | 13.90 s |

vroom itself (`v++`, `vlink` and `vtest`, 820 steps, `-O2`, six cores, 2027-01-02) is built by `v++` in 250 s of CPU with
this library and in 402 s with libstdc++; the two compilers run equally fast.  CI's `self-host` uses this library.

vroom's own containers stay (tried 2027-01-02, `std::vector` for `common::vector`).  Growing a million elements of 16 bytes
four times, on malloc's memory: 1.7 ms with `common::vector`; with `std::vector` and an allocator on `realloc`, 2.0 ms with this
library and 24 ms with libstdc++.  On a `BlockArena`, a million vectors of four: 30 ms, and 18 and 31 ms.  A hundred element types
take 1.4 G instructions to compile with `common::vector`, and with `std::vector` 2.5 G (7.3 G with libstdc++), and twice the
code.  And vroom's programs link no C++ library, which a `std::vector` that grows needs.  So it can pay only once vroom is always
built with this library; its 64-bit counts and the functions that take a `common::vector &` are then the work.

index-cpp's own part is about 3.5 G, so the library costs 2.4 G where libc++'s costs 11.7 G: a fifth.

### What an image saves

Tried on 2027-01-01 with the throwaway prototype of `hack/header-image`, on top of these headers (branch
`hack/stdlib-image`, never to land): the process's memory after all the library's headers, written to a file and
mapped by the next compilation.  One core, x86-64, task time of `v++`.

| Headers in the image | C++17 | C++20 |
| --- | --- | --- |
| vector, string, map, unordered_map, memory, algorithm, functional | 17.8 MB | 23.7 MB |
| all of ours | 46.3 MB (10.1 MB as zstd) | 56.1 MB (12.8 MB) |

| C++17 | libc++ | libc++, image | ours | ours, image |
| --- | --- | --- | --- | --- |
| a `main` of one line with those seven headers, `-O0` | 84.6 ms | 6.4 ms | 21.5 ms | 3.9 ms |
| the same, and a use of `map` and `vector`, `-O0` | 95.8 ms | 20.5 ms | 25.2 ms | 8.0 ms |
| Stockfish, 23 files, front end | 4,284 ms | 1,193 ms | 1,279 ms | 567 ms |
| Stockfish, `-O3`, objects | 6,347 ms | 2,694 ms | 1,975 ms | 1,281 ms |
| index-cpp, front end | 1,336 ms | 1,137 ms | 493 ms | 418 ms |

- The image holds all headers in each row; libc++'s image is 99 to 131 MB.
- The objects that were compared (the small files, and index-cpp at `-O0` and `-O2`) are the same bytes with and
  without it.
- It removes reading headers, not using them: the headers are 0.5 G of index-cpp's 5.9 G instructions.  So the two
  multiply, and what one more use of a type costs stays the goal for large files.
- Common instantiations in the image (`vector`, `map` and others of `int`, `string` and so on) add 12 MB at most and
  save 3 % of index-cpp's instructions and 8 % of Stockfish's.  Later, if at all.
- Not solved by the prototype: each image was made with the command line that used it.  A real one needs a key (edition,
  target, options, macros), names of headers that were not included, and no dependence on where libc is.

## Tests
- **libc++'s suite**, from the port, at `-O0` and `-O2`, hardened and not, in every edition from C++17.  Tests of its internals
  (`libcxx/test/libcxx`) do not apply.  A failure is fixed or has an issue.
- **A logging type** that records each construction, move and destruction and throws at each point in turn, for every container.
- **Extensions on and off**: the same results.
- **Real programs**: a port is built with `-stdlib=vroom` and runs its own tests.
- **Speed of the program**: index-cpp and Stockfish may not get slower than with libc++.
- **Compile speed**: the instructions of every header alone are recorded, so a header that grows is seen.

## Risks
- **Size.**  The streams, locales, `format` and `chrono` are most of the work and little of the gain.  What is written of them is what
  the projects use.
- **Two libraries in one process.**  A plugin or a prebuilt library may bring libc++ along.  The inline namespace keeps them
  apart, but for the types outside it, where two `type_info`s must still compare equal by name.
- **Code written for libc++ or libstdc++**: tests of `_LIBCPP_VERSION` and `__GLIBCXX__`, forward declarations of `std` names.
  We define neither macro; each project that minds gets a look.
- **Debuggers**: gdb's and lldb's printers know the other two libraries.  Ours needs its own.
- **The back end is next.**  With the minimal library, 65 % of index-cpp's `-O0` instructions come after the front end.

## For the owner to decide
1. **C++17 as the oldest edition?**  Proposed: yes; C++11 and C++14 would bring back the old forms of every constraint.
2. **May a program see names it did not include without a second compile**, once there is an image?  Proposed: yes, with a warning that names the
   missing header.  It is conforming, and it builds programs like index-cpp; the warning keeps them portable.  The danger is a program with
   `using namespace std` and a name of its own such as `size` or `byte`, which becomes ambiguous; there the name that was not
   included has to lose.
