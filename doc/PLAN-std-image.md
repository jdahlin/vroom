# Analysed headers as an image

Status (2026-12-31): a proposal.  A throwaway prototype works (branch `hack/header-image`, never to
land); nothing is built in the tree.

Goal: a unit's headers are not read, parsed or analysed again when an earlier compile did it.
For any headers, as they are: libstdc++, libc++, a project's own.  Headers of our own that are
cheaper to instantiate are not part of this (decided by the owner, 2026-12-31).

Decided by the owner, 2026-12-31: each toolchain has its own precompiled cache, made when vroom is built
or installed.  So an image holds more than a unit includes, and SI8 (what was not included is not
seen, macros too) comes before it can be used.

## What the prototype shows

`v++` stops after the `-include` files, writes all its memory as a file, and another process maps the
file privately at the same address and goes on with the main file.  One core of a Ryzen 9700X:

| | without | with the image |
|---|---|---|
| 7 library headers and a one-line `main`, `-O0` | 118 ms, 568 M cycles | 17.6 ms, 58 M |
| the same, `-O2` | 120 ms | 16.6 ms |
| 7 headers, a `map` and a `vector` of a class, `-O2` | 133 ms | 30.5 ms |
| `<bits/stdc++.h>` and the one-line `main`, `-O0` | 341 ms, 1713 M | 17.4 ms, 60 M |
| index-cpp (66,000 lines), `-O0` | 3.77 s | 3.57 s |

- The objects are byte for byte those of a compile without the image (all five).
- clang with a precompiled header takes 77 ms on the first row, 284 ms without one.
- Cycles are user mode.  About 8,000 page faults remain, in the kernel's part of the time.
- The image is 77 MB for the 7 headers, 163 MB for all; clang's PCH of the 7 is 10 MB.
- A large unit gains 0.2 s: there instantiation is the cost, not the headers (see below).

## What was wrong with the first `-fpch-image`, and what replaces it

| It had | Now |
|---|---|
| `malloc` interposed in the whole program, so that every table was in the image | the front end asks one allocator of our own; its memory comes from about 10 places already (`common/allocator.h`, `common/buffer.h`, `common/scratch.h`, `cplusplus/owned.h`, `port/reserve.cpp`, the lexer's scratch, a few direct calls), and none of them needs libc's |
| words of the program's data and thread-local block copied and patched, whatever they were | named state: 65 variables change while headers are analysed, and `sema` and the parser have none of them |
| pointers rebound by the loader one root at a time | the front end runs on a stack inside the zone, and goes on from there; the job is given to it when it does |

The 65 variables, in groups:
- the lexer's tables and chosen SIMD functions: the same in every process.  Tables become `constexpr`,
  functions are chosen by the loading process;
- caches: interned strings, the lexer's files, the directory and `#include` answers, shared text.  They
  move into one object that lives in the zone;
- a job's own: message sink, error jump, stack limit, regions.  Set by the process that loads.

Still needed: a `v++` at a fixed address (not PIE), because records hold pointers to functions and
constants; or those become numbers.  The prototype also needed libc where it was
(`setarch -R`); nothing of libc's is in the image once the table above is done.

## Which headers an image holds

1. **The unit's own leading block** of `#include`s, as written.  Exact by construction: the state is the
   one this file would have had, so nothing needs hiding.  It serves the same file compiled again,
   and every file that starts with the same block (a common first header, `-include`, a PCH).
2. **More than the unit includes** (every standard header).  Serves any file, the first time too.  Then a
   name whose header was not included must not be found.  `ModuleUnits` filters lookups by unit
   already; a header would be one.  Macros need the same.

The key: `v++`'s build, the options, the block, and the size and time of each file read.  Anything else
that the headers looked for and did not find is in it too, or a new file ahead in the search path is missed.
Whatever does not fit gives an ordinary compile: same result, only slower.

## Lazy analysis in `sema`

What is made on first use today: a class specialization's definition, a function's body, the
bodies of templates that are written but not used.  What is made at once, and what waiting saves:

| Made at once | Never used | Cost of that |
|---|---|---|
| the headers' declarations | most | 3 % of index-cpp, nearly all of a small file; the image removes it |
| the member functions of an instantiated class | 50,742 of 136,186 in index-cpp; 58,694 of 81,140 in 400 `vector<T>`s | 2 % and 5 % |
| its other members | 28,128 of 65,787; 26,214 of 53,539 | 1 % and 2 % |

"Never used" is: no lookup asked for the name in that class.  What each member costs later, when its
class is completed and checked, is not in the numbers.  They were taken with a counter that is
not in the tree.

So a member can wait (its class holds the pattern, and a lookup of the name makes it), and it is
worth less than it seems.  A member whose type is ill-formed must be reported though nothing names it:
only members written in a system header may wait.

Most of the time goes to what *is* used: about half of the front end's samples in index-cpp
are inside a function body being instantiated, 24 % inside `obligations_valid` (these overlap).
There the question is not to wait but to do less for each.  Instructions of index-cpp's front end, and
with throwaway slim headers:

| Tried | Result |
|---|---|
| A call deduced as one before finds its specialization (`Context::deduced_calls`) | in: -12.3 %, -17.2 % |
| A candidate refused by the shape of its parameters before deduction: `vector<T>` against a class that is no `vector` and has no bases | not in: refuses 22 % and 28 % of the candidates, saves 0.7 % and 1.0 %; deduction refuses them as cheaply |
| Keeping the parts of a body that do not depend on its arguments | there already: under 1 % of the time in substituted expressions is in ones that come out unchanged |
| Keeping substituted types beyond one substitution | not in: half of the 2.1 million are made again from the same arguments, and those take 3.5 % at most; most name a parameter or a member of the instance, which a key would have to hold |

Already there: the number of arguments, and parameters that are not dependent, are checked first.

So little work is done twice now.  What is left is work done once, spread thin: no function has more
than 1.4 %, and the first ones are accessors of the model of a few instructions each.  Handles that
cost less make it cheaper: accessors that are inlined without LTO (which the `release` preset has),
and fewer reads for each question.

## Steps

| | Step | Done when |
|---|---|---|
| SI1 | One allocator under the front end's memory, a zone when asked for | no front-end call of `malloc`; no slower without an image |
| SI2 | The 65 variables: `constexpr` tables, one object for the caches, the job's own apart | a list of what may change is checked by a test |
| SI3 | Write and map an image behind an option, for `-include` files | the table above, without `setarch`, on both hosts; the C++ suites give the same objects |
| SI4 | The leading block of the main file; the key, a cache directory with a limit on its size | a project built twice is faster the second time, and right after any header changes |
| SI5 | Smaller images and fewer page faults | under 10 ms for the first row |
| SI6 | Members of system headers' class templates made when looked up | 400 `vector<T>`s take 7 % less |
| SI7 | Cheaper handles in `sema`'s model | front end of index-cpp, in the `release` preset, before and after |
| SI8 | Images with more than the unit includes; visibility per header | every C++ suite gives the same result with and without |
| SI9 | Common instantiations in the image, then their compiled code | measured on index-cpp and Skia |

SI1 to SI4 are in order.  SI6 and SI7 are for large units and need none of the others.
`vbuild` is separate work and not touched here.
