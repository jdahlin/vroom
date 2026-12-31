# The standard library as an image

Status (2026-12-31): a proposal; nothing is built.  The numbers are from throwaway headers and
one file, index-cpp (66,000 lines, one unit, port `index-cpp-tests`).

Goal: `#include <vector>` parses nothing.  The library is there analysed, and a unit pays only
for the parts it uses.

## What was measured

One core of a Ryzen 9700X, unless threads are named.

| index-cpp, C++17 | libstdc++ 15 | slim `vector` and `unique_ptr` |
|---|---|---|
| front end | 9.9 G cycles | 6.1 G |
| `-O2`, 1 thread | 4.91 s | 3.75 s |
| `-O2`, 6 threads (prototype) | 3.00 s | 2.02 s |
| memory, 1 thread | 374 MB | 249 MB |

FTLC takes 1.38 s with one thread and 0.48 s with six, at `-O3`.

- Reading and analysing the 40 headers costs 0.28 G cycles: 3 % of this file.  It is most of
  a small file, so the image pays in projects of many small files, and here only once the rest
  is cheap.
- **Instantiation is the cost**: 6.2 M cycles for a `std::vector<T>`, 0.29 M for a slim one.
  An image of libstdc++ as it is would load fast and leave that.
- FTLC's image is tokens, not analysis, and saves it 4 %.  Its library is what is cheap.

So there are two parts, and each is useless as the answer alone: **the image** (no parsing) and
**a library that is cheap to instantiate** (what the image holds).

## 1. The image

**Contents.**  `sema`'s tables after analysing every standard header, the macros each header
leaves, and which header declares what.  Also analysed: the instantiations nearly every program
has (`std::string`, `vector<int>`, the streams).

**Making it.**  v++ makes it from the headers, once for each edition, target and set of options
that the headers read, into a cache directory.  Its key has v++'s own build and the headers'
sizes and times.  Shipping ready-made ones is possible later for a library of our own.

**Using it.**  The file is mapped, private and copy-on-write; nothing is read until it is touched.
`#include <vector>` resolves to a header the image has: its macros are defined and the
declarations of it and what it includes become visible.  A lookup finds a declaration in the
image by index; a class, body or overload set that nobody names is never read.

**What must change in `sema`** (rows of [RESEARCH-header-sharing.md](RESEARCH-header-sharing.md),
section 6):

| Today | Needed |
|---|---|
| `Table` reallocates (row 2) | reserved address space: the image's records first, the unit's after them, the same index with no compare |
| maps in `Storage` and `Context` (3, 6, 8) | a frozen table in the image and the unit's own in front; measured before at about 1 % |
| a name added to a scope writes old records (4) | scopes in two parts, or the private mapping takes the write |
| flags and caches on records (5) | the private mapping takes the write; no change for one process |
| pointers in records and nodes (7) | map at a fixed address, else relocate; which records hold any is not yet known |
| lowering visits every declaration (9) | visit what the unit used, or the image's size is paid in each file |

**Visibility.**  A name whose header was not included must not be found, or a program that lacks an
`#include` compiles.  `ModuleUnits` already filters lookups by unit; each header becomes one.

**Fallback.**  A unit reads the text as today when it defines a macro that the headers read
(`_GLIBCXX_DEBUG`), or a macro with the name of anything in them.  Same result, only slower.

## 2. The library

Slim versions of the templates that cost most, put in front of libstdc++'s: `vector`,
`unique_ptr`, then `function`, `sort`, `unordered_map`, `map`, `string`.

- **Compatible with libstdc++**: same layout, and the same meaning for each symbol both emit,
  because the linker keeps either one.  Helpers get names of our own.
- Written from the standard, not copied.
- Cheap because it is flat: no base class chain, no tag dispatch, `if constexpr` and builtins in
  place of traits, few functions per operation.
- Tested by libstdc++'s and libc++'s own tests, and by linking with objects that GCC and clang made.

The throwaway `vector` ignores the allocator, and is not `constexpr`.  A real one has both, and
will cost somewhat more than the table says.

## 3. Lazy analysis in `sema`

What is made on first use today: a class specialization's definition, a function's body, the
bodies of templates that are written but not used.  What is made at once, and what waiting saves:

| Made at once | Never used | Cost of that |
|---|---|---|
| the headers' declarations | most | 3 % of index-cpp, nearly all of a small file; the image (1) removes it |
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
with the slim headers:

| Tried | Result |
|---|---|
| A call deduced as one before finds its specialization (`Context::deduced_calls`) | in: -12.3 %, -17.2 % |
| A candidate refused by the shape of its parameters before deduction: `vector<T>` against a class that is no `vector` and has no bases | not in: refuses 22 % and 28 % of the candidates, saves 0.7 % and 1.0 %; deduction refuses them as cheaply |

| Keeping the parts of a body that do not depend on its arguments | there already: under 1 % of the time in substituted expressions is in ones that come out unchanged |
| Keeping substituted types beyond one substitution | not in: half of the 2.1 million are made again from the same arguments, and those take 3.5 % at most; most name a parameter or a member of the instance, which a key would have to hold |

Already there: the number of arguments, and parameters that are not dependent, are checked first.

So little work is done twice now.  What is left is work done once, spread thin: no function has more
than 1.4 %, and the first ones are accessors of the model of a few instructions each.  It gets cheaper
in two ways: a library that asks for less (2), and handles that cost less (accessors that
are inlined without LTO, which the `release` preset has; fewer reads for each question).

## Steps

| | Step | Done when |
|---|---|---|
| SI1 | Slim `vector` and `unique_ptr`, complete | index-cpp's front end below 6.5 G cycles; library tests and mixed linking pass |
| SI2 | `Table`s in reserved address space, frozen and own hash tables | no more than 1 % slower without an image |
| SI3 | Write and map an image; `#include` of a header in it parses nothing | a file with 40 headers and an empty `main` below 0.03 G cycles (0.28 today) |
| SI4 | Visibility per header, and the fallback | every C++ suite gives the same result with and without the image |
| SI5 | The other slim templates, by profile | each shows its gain on a real port |
| SI6 | Members of system headers' class templates made when looked up | 400 `vector<T>`s take 7 % less |
| SI7 | Cheaper handles in `sema`'s model | front end of index-cpp, in the `release` preset, before and after |
| SI8 | Common instantiations in the image, then their compiled code | measured on index-cpp and Skia |

SI1 and SI2 do not depend on each other.  SI1 gives the most on large files, SI3 on small ones.

## Decisions for the owner

- **SD1. Own headers in front of libstdc++.**  The C++ library was to stay external.  Recommended:
  yes, for the templates that a profile names.
- **SD2. Compatible with libstdc++, or a library of our own as FTLC has.**  Recommended:
  compatible, or vcpkg's prebuilt libraries stop linking.
