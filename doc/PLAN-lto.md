# Link-time optimization

Status (2026-12-30): L1 to L6 are done on ELF targets, for C, C++ and Rust: `v++ -flto` and `vlink` compile units at link time, and small functions are inlined across files, C's into C++ and the other way too, and what nothing reaches is dropped.  For other object formats `-flto` still warns that nothing is optimized at link time.

**Goal** (the owner, 2026-12-29): as good as gcc, clang and MSVC, measured against each one's own link-time
optimization, in the speed of the program and in the time of the build.  CPython is the first program.

## What it is compared with

| Compiler | Options | Where |
|---|---|---|
| clang | `-flto=thin`, `-flto` | Linux x86-64 |
| gcc | `-flto` | Linux x86-64 |
| MSVC | `/GL` and `/LTCG` | Windows x64, a table of its own: another ABI and C library |

Each also without link-time optimization, so that what it gains is told from what the compiler does anyway.  Same
source, same options, no profile.  Programs: CPython, zlib, Stockfish, and one of V8 or Skia later.  Numbers: cycles
and instructions of the program, size of `.text`, processor time and wall time of a full build, and wall time of a build
after one file changed.

## Design

As ThinLTO, not one large unit: what vroom sells is compiling in parallel, a file at a time
([PLAN-codegen-architecture.md](PLAN-codegen-architecture.md), CA8).

1. **Compile.** `v++ -c -flto` runs the front end and writes an object that holds the whole unit as code generation
   gets it: symbols, attributes, types, strings, `asm`, data, and the functions as VIR in the binary form
   ([SPEC-vir.md](SPEC-vir.md) 11a).  (Not the data as machine sections beside VIR functions: what the back end asks
   about a symbol is in the unit, and data nothing refers to can go too.)  Beside it a summary: per function its linkage, `vir::inline_cost`, what it calls and refers to.
2. **Resolve.** The linker resolves symbols as it does now.  From the summaries alone, on one thread, it decides which
   definition is kept, which functions nothing outside the VIR objects sees, which are dead, and which
   function each unit takes from others.
3. **Generate.** Each unit is compiled by itself, on all threads: its functions and copies of those it takes, through
   the inliner and the pass table that exist.  The result does not depend on the number of threads.
4. **Link** the objects that come out, in the same process.

The inliner reads callees from `codegen::gen::PrebuiltFunctions`; a unit read from an object fills the same store.

Not chosen: one unit of the whole program (clang's full `-flto`), which is one thread's work and compiles
everything again after each change; native code beside the VIR (gcc's fat objects), which compiles twice.

### What is hard

- **C was not inlined on VIR.**  The C walker inlined while it read the syntax tree, which a function from another file
  does not have.  L5 saves C's functions as VIR, and they go through `vir/inline.cpp` ([PLAN-vir-inline.md](PLAN-vir-inline.md)).
- **References.**  A function names symbols, strings, tables, labels, signatures and `asm` by the unit's own numbers.
  They hold in a unit read whole (L2); in a function that another unit takes they are renumbered, and a `static` it
  refers to needs a name that is unique in the program (L4).
- **Lowering asks the front end** (`cc::Unit`, `SymbolInfo`) for sections, visibility, target features and options.  What it asks
  has to be in the object, and functions with different options must not be inlined into each other where it matters.
- **Alias tags** mean the same in every unit and language (`gen::AliasTag`): C had numbers of its own until L5, and a store of
  one language and a load of the other would have been taken for different objects.
- **Definitions that differ** between copies of one inline function, symbol interposition with `-fPIC`, `asm` at file level that
  names a `static`, and `__attribute__((used))`.

## Steps

| Step | What | Done when | Status |
|---|---|---|---|
| L0 | Measure what link-time optimization gives CPython with clang and gcc | the table is here | done: "CPython" below |
| L1 | The binary form of VIR | every unit of `vtest vir` goes through it; damaged input is refused | done |
| L2 | A compiled unit as bytes, and read back; code generated from it is the same as without | `vtest unit-reread`: the objects of the C++ run programs are the same bytes | done for C++ and Rust (`-fvir-reread`); C's units go through bytes with `-flto` alone |
| L3 | `v++ -flto` and `vlink`: the unit in an object file with a header that refuses another compiler's and damaged ones, the options it was compiled with, and source locations for `-g`; VIR objects, also in archives, compiled at link time, nothing taken across files; mixed with native objects | zlib and Stockfish build and pass; output the same for every `-j` | done: Stockfish through its port is the same bytes as without `-flto`; zlib through its port, with L5 |
| L4 | Summaries and functions taken across files, for C++ | a run test and a shape test across two files; Stockfish measured | done: `driver-link-time`, and the table below |
| L5 | C's functions inlined on VIR | PLAN-vir-inline's I4 | done: SQLite's text is 16% smaller and its compile 8% cheaper, and C takes part in L2 to L4 |
| L6 | Functions and variables that nothing reaches are dropped | a link test; zlib and Stockfish measured | done: `driver-link-time`; zlib's text is a third smaller |
| L6b | What else only the whole program shows: functions nothing outside sees, dead parameters, one implementation of a virtual function | measured each | measured, and not built: under 1.5% each ("What L6b would give" below) |
| L7 | A cache of generated units, and `vbuild` | a build after one changed file is within clang's ThinLTO's time | open: [#1840](https://github.com/jdahlin/vroom/issues/1840) |
| L8 | Windows x64: COFF objects and the PE linker, `/GL` and `/LTCG` | the MSVC table | open: [#1841](https://github.com/jdahlin/vroom/issues/1841); Mach-O [#1842](https://github.com/jdahlin/vroom/issues/1842), WebAssembly [#1843](https://github.com/jdahlin/vroom/issues/1843) |

L2 is in `frontend/cplusplus/c/unit-records.cpp` (the unit's tables), `codegen/gen/function-builder.cpp` (the function store) and
`codegen/built-unit.cpp` (both, and `-fvir-reread`).  It is read in the process that wrote it: the options and what
tells a location's file and line are handed over, not written, and only the VIR part is checked for damage.

L3 is `codegen/link-unit.cpp` (the object: a symbol table for `ar`, `nm` and the linker, and `.vroom.unit`),
`vroom/link-time.cpp` (the unit's compile run again: the object has its typed `CompileJob`, written and read by `vroom/serialize.cpp`, and the unit stands in place of the source) and
`ld/link-units.cpp`.  The linker links twice: once to see which objects are in the link, then, with those that held units
compiled, from the start, until none is left; so what the made code refers to (`memcpy`) takes its archive member as ever.
Only functions and symbols something reaches are written, and zeros are squeezed out (`common/zero-squeeze.h`): Stockfish's
`search.o` is about 370 KB (native 151 KB, clang's `-flto=thin` 171 KB), was 1.9 MB.  `-march=native` means the machine that links.  Tests: `vtest unit-reread` (12,688 link-time objects
and reread ones are the same bytes as direct ones) and `driver-link-time` (programs, archives, mixes, any number of threads, and what
is refused).

L4 is `codegen/link-exports.cpp` (what a unit offers, and the copies in the units that take it) and `TakesDecision` in
`vroom/link-time.cpp`.  `v++ -c -flto` does the first half of the inliner's work (`virbuild_functions_reduce`) and
writes the functions as they are then, so the link does not do it again; beside the unit is a table of its functions
of a cost up to 90, readable without the unit.  From these tables, on one thread, the link decides who takes what; a
function reached only through a taken one has to be smaller at each step.  A `static` that a copy names gets a hidden
name of its own (`NAME.vroom.N.HASH`).  Units compiled with different options (but for `-I`, `-D`, `-W` and the like)
take nothing from each other, nor does a unit take a function with `asm`, a label's address or variable arguments.

#### CPython 2026-12-31

3.14.11 through its port on x86-64, `-O3` as its configure chooses, no profile (`--enable-optimizations` is off), LTO by
`--with-lto` (clang's is ThinLTO).  Speed: the time of 37 programs of pyperformance that need no other package, the best of 9
values of 3 processes each on one idle core, as the geometric mean of the ratios to clang without LTO: smaller is faster.
One program moves by up to 15% with where its code lies (a few by more), and the mean by 1 to 2% with the build: on 2026-12-30, against
another build of clang's, v++ had 1.043 and 1.002, clang's `-flto` 0.988 and gcc 0.950.  Build: wall time of the port's install
without its tests, configure among it, at `-j 6`, measured once on 2026-12-30, as was gcc's `-flto` row (against that day's clang).

| | time of the programs | `.text` and read-only data | build |
|---|---|---|---|
| v++ | 1.041 | 5.22 MB | 24 s |
| v++ `-flto` | 1.015 | 6.34 MB | 30 s |
| clang 23 | 1.000 | 4.87 MB | 39 s |
| clang `-flto=thin` | 1.002 | 5.44 MB | 91 s |
| gcc 15 | 0.964 | 5.56 MB | 42 s |
| gcc `-flto` | 1.005 | 5.91 MB | 82 s |

`make test` passes in the port's install (49,011 tests, 2026-12-30).  Link-time optimization gives v++ 2.5% for 21% more text; clang
nothing that is above the noise for 12%.  Furthest behind clang without it: `telco` (1.27), `unpack_sequence` (1.22),
`scimark_sparse_mat_mult` (1.16), `scimark_fft` (1.15); ahead: `regex_effbot` (0.78), `nbody` (0.89), `xml_etree_generate` (0.91).

The interpreter by itself, six small programs without `-flto`, `-O3`, against main of 2026-12-31 and gcc 15.  Instructions and taken
branches are exact to 0.1% (`js`: 0.5%); cycles are not given, since one build is off by up to 8% with where its code lies.

| | `nb` | `ob` | `cp` | `js` | `co` | `lst` |
|---|---|---|---|---|---|---|
| main, M instructions | 1956 | 2243 | 1732 | 1549 | 1501 | 2965 |
| v++ | 1810 | 2106 | 1627 | 1464 | 1405 | 2752 |
| gcc 15 | 1809 | 2178 | 1627 | 1404 | 1429 | 2847 |
| main, M taken branches | 237 | 257 | 204 | 216 | 139 | 353 |
| v++ | 187 | 211 | 164 | 175 | 118 | 294 |
| gcc 15 | 197 | 221 | 164 | 170 | 127 | 306 |

What each piece is worth, by leaving it out (instructions of the six; SQLite's speedtest1, zlib's compression at `-6` and decompression):

| | CPython | SQLite | zlib |
|---|---|---|---|
| `place-blocks` | 0.7 to 11% | 9% | 0 |
| a join has its values where its usual way in has them | | | 22% at `-6` |
| a loop keeps in registers what its usual rounds read | 0 | 0 | 7% |
| a constant is made where it is written over | 0.1 to 0.4% | 0 | 5% decompressing |
| a call that is a jump needs no frame | 0.3 to 2% | 0.2% | 0 |
| a function passed to an inlined one is inlined | 0 to 2% | 0 | 0 |
| a frame's address that is only compared needs no `rbp` | 0.4 to 1.5% | 0 | 0 |
| the last jump to a dispatch gives its register up (`vir_is_jump_target`) | 0.2 to 2% | 0 | 0 |
| `-O3` inlines where the call is much of the time | 0 to 1%, and 0.75% of the cycles (Stockfish 0.7%) | not at `-O2` | not at `-O2` |

And in taken branches: seldom code last 4 to 11% (SQLite 5%, zlib 28%), moves of one way in front of the branch 1 to 4%, the usual return's own
epilogue 1 to 4% (SQLite 1.6%) for 2% more text, `dispatch-copies` 3% in three of the six.

On 2027-01-01 what was worth less than it cost in code went again, in two rounds.  Nothing in SQLite or zlib, and in CPython:

- nothing: `field-masks`, `split-conditions`, two constants chosen by a bit in `if-conversion`, stores to the same base in `overwritten-stores`,
  the field behind an indexed address in `address-offsets`, a shifted index in `increment-sink`, loops told from edges that only go back in the array,
  a tail call in front of what lets a local's address out, a guess for two small fields and for a constant returned;
- 0.1 to 0.5%: calls in cold blocks that save registers themselves (the largest: a second kind of frame, the unwind rows, debug values and the
  allocator's checker knew of it), `unlikely-arms`, a pointer known not to be null where one way accessed it, a symbol's address with a bit set,
  moves behind a branch, early returns behind the code with the frame.

- up to 1.3%, 0.5% in the mean: loop ranges that overlap nest and are not merged to one (`vir/loops.cpp`).  A function with many cleanups has
  hundreds of them, each in the one before, and compiled in quadratic time (`sema-growth`, `member-cleanups`).

Together they cost 1.6% more instructions in the six programs.  The end of a loop's round copied to both arms went too: it had mended `unpack_sequence`, which was
12% slower than with main, and the other cuts took most of that back: 3 to 10% more cycles than main in a loop of unpacking alone, 2% fewer instructions.

37 programs of pyperformance, four rounds of random function orders, before all of these went: v++ 8.6% (standard error 0.6%) faster than main of
2026-12-31, gcc 9.4% (0.5%).

How to measure cycles: 24 links, each with every function in another random place (`-ffunction-sections`, lld's `--shuffle-sections`), the least of 3 runs, each of
a fresh copy of the binary: the physical pages that the file cache has for a file are worth up to 40% for as long as they stay.  An order of the
functions leaves the evaluation loop as it is, which is luck of its own.

Where the cycles go, by hardware counters (Zen 5): `js` and `cp` wait for code (41 to 50% of the dispatch slots, as with gcc), the other four for data and units.

The interpreter whose instructions are functions that jump to each other (`cpython[tail-calls]`, which needs `preserve_none` and `musttail`) takes 3.8%
more cycles with v++ than the ordinary loop, so the port does not use it unless asked.

Tried and left out: aligning only the heads of true loops (`ob` +3%); moving the seldom blocks behind a return as well (`ob` +3%); joining blocks that
only pass a value on between the rounds of `thread-branches` (no fewer jumps, 0.3% more instructions in `ob`).

CPython in a shared library (`cpython[shared]`), one layout, the least user cycles of 3 runs (`nb`, `ob`, `cp`, `js`, `co`, `lst`) and
the instructions of `nb`.  All that `--enable-shared` costs is between the files of libpython and in finding the thread's state:

| | M cycles | `nb`, M instructions |
|---|---|---|
| `--enable-shared -fno-semantic-interposition` | 526, 455, 511, 403, 347, 637 | 2159 (2160 without the option) |
| ... `-Wl,-Bsymbolic-functions` (41,804 calls through stubs, then 4,756) | 512, 444, 489, 401, 360, 619 | 2141 |
| ... `-ftls-model=initial-exec` (no `__tls_get_addr`) | 426, 381, 416, 364, 305, 519 | 1854 |
| the interpreter in one piece | 416, 379, 423, 365, 295, 529 | 1853 |

`-fno-semantic-interposition` alone gives 0.1 to 0.3%: as clang, v++ inlines a library's functions without it.

#### Stockfish 2026-12-29

x86-64, its own options (`-O3 -msse4.1 -mpopcnt`), `bench 16 1 10`, 359,960 nodes in all; the least user cycles of 5
runs on a loaded machine (3% apart is noise); `processor` is compiling and linking together.  libc++, but gcc's libstdc++.

| | `.text` | objects | G instructions | G cycles | processor, G instructions |
|---|---|---|---|---|---|
| v++ | 488 KB | 79.7 MB | 6.432 | 2.9 | 70 |
| v++ `-flto` | 471 KB | 2.5 MB | 6.414 | 2.8 | 71 |
| clang 23 | 420 KB | 79.6 MB | 5.466 | 2.6 | 132 |
| clang `-flto=thin` | 426 KB | 1.7 MB | 5.436 | 2.7 | 143 |
| clang `-flto=full` | 422 KB | 1.7 MB | 5.430 | 2.5 | 141 |
| gcc 15 | 661 KB | 79.8 MB | 5.295 | 2.6 | 170 |
| gcc `-flto` | 516 KB | 4.7 MB | 5.308 | 2.8 | 153 |

Link-time optimization gives no compiler more than 1% of this program's instructions: its hot code is one file and headers.  What is
left between v++ and clang (18% of the instructions, 16% of `.text`) is there without it.  (v++ on 2026-12-30: its SSE
instructions now read aligned operands from memory, 5% fewer instructions and about the same cycles.)  `.text` is 4%
smaller than without it (515 KB before L6 dropped what nothing calls), the same as with sections and `--gc-sections`.  The objects are 1.5 times clang's.

L5: a C unit's functions are walked to VIR before any code is made, up to `canon` (`codegen_functions_save`), and kept as a C++
unit's are; what follows is the same code.  `-flto` writes the unit when every function could be kept; at `-O0`, with
`-fno-inline`, or where one cannot be, the object is a native one.  Of the syntax tree the object has what initial values
and builtin calls need (`InitialNodes` in `codegen/link-unit.cpp`), with `-g` all of it.  The edition (`-std=`) does not make two units
different.  Tests: `driver-link-time` (C and C++ taking from each other) and the C and C++ run suites with `-flto`
(`vcc-link-time` and its like, in CI's `checks` job).

L6: at link time each function and variable of a unit gets a section of its own (`Options::sections`), and
`ld/section-gc.cpp` runs without `--gc-sections` too, with everything as a root but those sections: native objects,
assembly and sections named in the source stay whole.  A symbol with the source's `used` stays (`CcAttributeFlagUsed`, a retained
section), as do a shared object's exports.  Dropped functions are still compiled: code generation comes before the collection ([#1845](https://github.com/jdahlin/vroom/issues/1845)).

#### What L6b would give 2026-12-30

- **Functions nothing outside sees.**  Built and measured, then left out: the linker marked a unit's definitions that no
  other object names and the output does not export, and the unit was compiled with those `static` (one call: inlined;
  a variable nothing writes: its value).  SQLite's file linked with a program: `.text` 64 bytes smaller (of 1 MB) and the
  same instructions run; zlib: the same; Stockfish: 1.2 KB larger and the same instructions.  L4 has taken the small
  ones and L6 has dropped the uncalled ones already, and what one other file calls is not such a function: each unit is
  compiled by itself.  gcc, which has the whole program as one, makes `static` of those too.
- **Dead and constant parameters.**  From gcc's `-flto` with and without `-fno-ipa-sra -fno-ipa-cp`, not built: Stockfish
  runs 1.2% fewer instructions with them for 2.7% more `.text`, SQLite 0.3% fewer for 1.1% more, zlib the same for 2% more.
- **One implementation of a virtual function.**  gcc's `-fno-devirtualize -fno-devirtualize-speculatively` changes
  nothing in Stockfish; zlib and SQLite have no virtual functions.  A program of many classes has not been measured (V8 or Skia, through its port): [#1846](https://github.com/jdahlin/vroom/issues/1846).

#### zlib 2026-12-29

x86-64, `-O3 -fPIC`, its library's 15 files and a program that deflates (level 6, 3 times), inflates (20 times) and checks
(CRC-32 and Adler-32, 40 times) 3.3 MB; instructions and the least user cycles of 5 runs, in G (3% apart is noise).  zlib itself is built
and linked through its vcpkg port with each compiler too.

| | `.text` | objects | deflate | inflate | checks | compile and link, G instructions |
|---|---|---|---|---|---|---|
| v++ | 70 KB | 131 KB | 2.43, 1.25 | 1.99, 1.15 | 0.92, 0.22 | 1.5 |
| v++ `-flto` | 46 KB | 874 KB | 2.42, 1.25 | 1.99, 1.13 | 0.92, 0.22 | 1.7 |
| clang 23 | 69 KB | 138 KB | 1.61, 1.20 | 1.74, 1.13 | 0.93, 0.22 | 7.6 |
| clang `-flto=thin` | 48 KB | 254 KB | 1.61, 1.21 | 1.74, 1.12 | 0.93, 0.22 | 8.0 |
| gcc 15 | 78 KB | 149 KB | 1.75, 1.22 | 1.76, 1.17 | 0.95, 0.21 | 14.2 |
| gcc `-flto` | 44 KB | 481 KB | 1.76, 1.22 | 1.75, 1.16 | 0.95, 0.21 | 10.2 |

No compiler makes zlib faster at link time; all three drop what the program does not call (v++'s text was 74 KB before L6).

2026-12-31: `slide_hash` is vectorized where it is inlined, too.  `minigzip` at `-O2` on a file of 24 MB, G instructions and the least G
cycles of 5 runs: `-1` 1.55, 0.75 (before 1.98, 0.82; clang 1.36, 0.72; gcc 1.76, 0.78), `-6` 5.26, 2.56 (before 5.68, 2.60; clang
3.78, 2.49; gcc 4.19, 2.55).  The instructions left are `longest_match`'s: its walk along a hash chain reloads three values from the
stack that clang has in registers, for 1% of its cycles.

What is left:

- **Size of the objects** ([#1844](https://github.com/jdahlin/vroom/issues/1844)): 3.4 times clang's.  A small file's is 35 KB, most of it types, tags, attributes and constants of headers
  that nothing kept names.

Deflate took 50% more instructions than clang's in 3% more cycles in the table's program, 39% more now in `minigzip -6`.
