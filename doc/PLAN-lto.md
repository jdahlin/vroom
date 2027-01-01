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

The interpreter's loop by itself, user cycles of six small programs, the mean of 8 code layouts each, the builds in turn: v++ takes
2% fewer than before `unlikely-arms` counted references and the allocator moved registers in front of a branch, and gcc 6% fewer
than that (from 1.5% more in `lst` to 11% fewer in `co`).  The way for an object that is freed is behind the function's code now, as gcc
has it; what gcc still does better is moving fewer registers and jumping less over short tests.  The 37 programs after that change:
1.033, gcc 0.950, on a loaded machine: no difference that this measurement can show.

Then the functions around the loop, where most of what was left to gcc is: a call that rarely runs saves its registers itself
(`_PyObject_Malloc` and `_PyObject_Free` push nothing on their usual way), a jump to another function needs no frame, a pointer that one
way read through is not tested on it, and bit-fields set one after another are one store (`PyUnicode_New`).  Instructions of the same six
programs, against gcc: 1.3% more (3.1% before); against clang: 0.6% more (2.4% before).

| | `js` | `nb` | `ob` | `co` | `cp` | `lst` |
|---|---|---|---|---|---|---|
| v++ before | 1528 M | 1883 M | 2173 M | 1469 M | 1689 M | 2853 M |
| v++ | 1492 M | 1878 M | 2123 M | 1427 M | 1663 M | 2811 M |
| clang 23 | 1460 M | 1856 M | 2150 M | 1432 M | 1613 M | 2851 M |
| gcc 15 | 1411 M | 1808 M | 2176 M | 1429 M | 1624 M | 2847 M |

Cycles moved less: 1% fewer over the 8 layouts, where clang takes 1% and gcc 5% fewer than v++ now does.  The 37 programs are not measured again.

Then branches: a choice between two constants one apart, or 0 and a power of two, is computed (`if-conversion`), and branches are guessed
(`vir/branch-prediction.cpp`), so that what seldom runs stands last (`-freorder-blocks`).  The same programs, millions of
instructions, of taken branches and of user cycles; cycles are the mean of 8 layouts, the best of 4 or 5 runs in each, two builds in turn:

| | `js` | `nb` | `ob` | `co` | `cp` | `lst` |
|---|---|---|---|---|---|---|
| v++, instructions | 1490 | 1878 | 2127 | 1423 | 1664 | 2799 |
| gcc 15, instructions | 1402 | 1808 | 2176 | 1429 | 1625 | 2847 |
| v++ before, taken | 203 | 237 | 228 | 127 | 189 | 327 |
| v++, taken | 191 | 212 | 221 | 126 | 179 | 302 |
| gcc 15, taken | 170 | 196 | 222 | 126 | 163 | 306 |
| v++, cycles against before | -2.9% | -2.3% | -0.4% | -1.6% | -3.8% | -3.9% |
| gcc 15, cycles against v++ | -3.9% | -3.6% | +0.6% | -7.9% | -3.4% | +0.5% |

In the mean v++ takes 2.5% fewer cycles than before and gcc 3.0% fewer than v++ (standard errors 0.5 to 2% for a program).  Text and
read-only data: 5.30 MB, and 6.82 MB with `-flto`.  CPython's own tests pass with and without `-flto` (48,281 run).
The 37 programs are not measured again.  Built, measured and left out, each for more cycles:

- Moving the seldom blocks that stand behind a return as well: `ob` +3%.
- Aligning only the heads of true loops: `ob` +3%.  Aligning places that are jumped back to helps too.
- Letting a call on less than half of the ways save its registers itself, not only one in a cold block: 0.1 to 0.5% fewer
  instructions in four of the six programs (0.7% more in `js`), but no fewer cycles (0.3% more in the mean, standard error 0.2%,
  measured as below) and 0.5% more text.

How to measure: 24 layouts, and a fresh copy of the binary for every run.  8 layouts do not show 1 to 2% in one program, and the
physical pages a file's cache happens to have are worth up to 40% for as long as it stays there (23 times the misses in the
instruction cache; copies of the same file have none of it).  The tables above are from before that was known.

Then what gcc inlines and v++ did not, in user cycles, the standard errors 0.2% for a mean and 0.3 to 0.5% for a program (`co` 1.1%):

- A function passed to an inlined one is inlined there as well (`_PyFloat_ExactDealloc`, given to `_Py_DECREF_SPECIALIZED`): 1.0%
  fewer in the mean, up to 1.3% fewer instructions, 0.1% more text.
- At `-O3`, a call that takes 15% of the time of its caller and callee together, a wrapper's, up to the size of one in a loop of a
  loop: 1.0% more text (5.36 MB) and, measured as below, 0.75% fewer cycles (standard error 0.22): `nb` -1.2%, `ob` -0.8%,
  `cp` -0.6%, `js` -0.5%, `co` -0.5%, `lst` -0.9%, of which `nb` and `lst` are certain by themselves.
  `nb` makes 32.0 million calls (38.2 before both, gcc 31.9), `cp` 23.8 (gcc 24.7).  Stockfish: 0.7% fewer, its text the same.

gcc's 7.9% in `co` is mostly not better code: both run as many instructions, and the difference is indirect jumps guessed wrong,
which changes with the layout.

Left in `js` (31.3 million calls, gcc 27.5): `encoder_listencode_list` and `_dict`, which call each other in a circle, are not
inlined into `encoder_listencode_obj`, `_PyDict_Next` is not inlined into `PyDict_Next`, and `new_keys_object` runs 90 instructions where gcc has 55.

The timing method since: 24 links, each with **every function** in another random place (`-ffunction-sections`, lld's
`--shuffle-sections`), the least of 3 runs, each of a fresh copy of the binary (the physical pages that the file cache has for a
file are worth up to 40% for as long as they stay).  Before, only the object files were shuffled, and the order of the functions
inside each stayed: an accident of that order was in all 24.  It made the rule above look 1.9% worse in `js`, with the same
instructions, branches and wrong guesses, but the decoder waiting for code; in random order that is gone.  It also
made gcc look 3.5% ahead of v++; it is 2.0%.  The numbers further up are from the older ways.

The interpreter whose instructions are functions that jump to each other (`cpython[tail-calls]`, `--with-tail-call-interp`), which
needs `preserve_none` and `musttail`, and gcc; user cycles against v++'s ordinary loop (standard errors 0.3% for a mean, 0.3 to 1.2% for a program):

| | `nb` | `ob` | `cp` | `js` | `co` | `lst` | mean |
|---|---|---|---|---|---|---|---|
| v++, tail calls | +2.3% | +2.7% | +3.5% | +1.9% | +9.2% | +3.3% | +3.8% |
| gcc 15, ordinary loop | -2.5% | -0.3% | -2.8% | -4.3% | -1.8% | -0.2% | -2.0% |

It is no gain with v++, so the port does not use it unless asked: 0.3 to 5% more instructions (`nb` 1920 M, 1853 M in the loop) and
0.4% more text.  gcc 15 has no `preserve_none` for x86-64.

2026-12-31, the ordinary loop with main merged, `place-blocks`, loop ranges that nest, comparisons that follow from others
(`thread-branches`); user cycles against v++ before all of these, 24 random orders (standard errors 0.2% for a mean, 0.3 to 0.7% for
a program):

| | `nb` | `ob` | `cp` | `js` | `co` | `lst` | mean |
|---|---|---|---|---|---|---|---|
| v++ now | -5.0% | -1.7% | -1.0% | +0.1% | -1.3% | +0.9% | -1.4% |
| gcc 15 | -2.6% | -0.3% | -3.4% | -4.0% | -1.4% | -0.2% | -2.0% |

gcc is 0.6% ahead in the mean.  How much of it is main's is not measured.  The dictionary lookup lost 7 of 27 stores to the stack,
which `js` does not show in cycles: 0.6% fewer instructions and 2.6% fewer stores, still 5% and 11% more than gcc's.  `lst` made 0.9%
more branches than before: `thread-branches` split the interval tests of `PyLong_FromLong`.  With that mended it runs 0.6% fewer instructions
(a round 1828, 1840 before), but its cycles stay (+0.6%, standard error 0.35%); the mean is -1.8%, gcc's -2.4% in the same run.  Left in the lookup: the key is reloaded from the stack each probe, because registers go to values
that live across the comparison call, which gcc takes to be unlikely.

Where the cycles go, by hardware counters (Zen 5, 8 dispatch slots a cycle; 24 random orders, one run each):

| | `js` v++, gcc | `cp` v++, gcc | `nb` v++, gcc | `ob` v++, gcc | `co` v++, gcc | `lst` v++, gcc |
|---|---|---|---|---|---|---|
| slots without instructions to run (front end) | 44%, 41% | 50%, 48% | 17%, 22% | 12%, 9% | 14%, 16% | 11%, 9% |
| slots waiting for data or units (back end) | 5%, 7% | 6%, 6% | 29%, 22% | 25%, 25% | 27%, 20% | 28%, 24% |
| wrong guesses, M | 1.38, 1.35 | 0.62, 0.62 | 0.66, 1.28 | 0.35, 0.40 | 1.12, 1.25 | 0.35, 0.35 |
| taken branches, M | 184, 170 | 172, 164 | 193, 197 | 218, 222 | 122, 127 | 300, 306 |
| loads fed by a store under way, M | 123, 109 | 103, 108 | 216, 188 | 169, 182 | 104, 100 | 250, 224 |

`js` and `cp`, where gcc leads most, wait for code.  In `js` the front end costs v++ 20 M cycles more than gcc and the back end 6 M fewer; the gap
is 16 M.  It is not the caches of data, wrong guesses or the amount of hot code (90% of the samples are in 30 KB with both, of a 32 KB
instruction cache): v++ has 8% (`js`) and 5% (`cp`) more taken branches.  The other four wait for the back end, `lst` and `nb` with more loads fed by stores.

Which jumps those are, from the processor's branch records (samples per function are not to be trusted here: they blamed
`py_encode_basestring_ascii`, which has half of gcc's jumps with v++): the conditional ones, where the way mostly taken stands behind the other.
A better order would save 52 M of them in `js` (gcc's 36 M) and 55 M in `cp` (48 M).  One cause was not the guesses: code that needs
no frame was put in front of the prologue whatever the layout said, so each early return stood in the usual way.  It now stays where the
layout has it (x86-64), and a way that only returns a constant is guessed to be the rarer one.  Taken branches, M, and cycles against the
build before `place-blocks` (24 random orders, 3 runs each, machine not idle):

| | before | now | gcc |
|---|---|---|---|
| `js`, taken branches | 183.8 | 181.5 | 170.0 |
| `cp`, taken branches | 172.1 | 171.3 | 164.3 |
| `js`, cycles (standard error 0.6 to 0.8%) | -0.8% | -1.4% | -4.4% |
| `cp`, cycles (0.4%) | -0.1% | -0.4% | -2.9% |
| mean of the six (0.2%) | -1.6% | -1.7% | -2.0% |

So a sixth of the gap in `js` is closed and the change in cycles is within the error.  What is left in `js` is mostly in `long_to_decimal_string_internal`,
`_copy_characters` and `_Py_dict_lookup`; in `cp` in the evaluation loop, `_Py_Dealloc` and the frame functions.  arm64 still puts every block without a frame in front.

(All the v++ layouts of that table loaded the newest build's extension modules, `_json` among them: `js` there shows only what changed in the
interpreter itself.  Later layouts have modules of their own.)

Next to it, by function against gcc: more than half of what was left of `js` was the encoder in `_json` (24.8 M taken branches, gcc 18.1 M).  A value's reload or move on one
way out of a branch stood behind the function's end, two jumps for one instruction, in `encoder_listencode_list` in each round.  It stands
behind the branch now where that costs the other way nothing, and on the way back to a loop's top.  `js`: 181.0 to 179.6 M; `cp` the same (171.6); cycles of the six
-0.2% (standard error 0.17%), none slower beyond the error.  In that run gcc is 0.2% ahead of the build without this (0.20%): the two are level, with `nb` 3% for
v++ and `js` and `cp` 3% and 2% for gcc.

Then the tail calls, by function against gcc (which calls end in a jump): one address in the frame that got out anywhere, or one
`__builtin_frame_address(0)`, made every call of its function a call.  `encoder_listencode_obj` asks how deep the stack is before it goes into a list or
a dictionary, and returned through itself from each integer and string.  Only the calls behind such an escape are kept from it now: 176 more tail
calls in the interpreter (3390, gcc 3367), and `js` 180.4 to 178.0 M taken branches (16 runs, standard error 0.2 M; gcc 170.6) with 0.6% fewer instructions.
The cycles of the six: +0.25% (0.20%), within the error, and four of the six run the same instructions as before.

What gcc still has there: a copy of `_copy_characters` for the callers that do not check, which returns nothing and so ends in a jump to `memcpy` (1.2% of `js`'s
taken branches); and `unicode_dealloc`'s last call (0.3%), which comes behind the scope of the variable whose address got out.  VIR has no end of a
variable's scope.

Then the returns: 5.0% of `js`'s taken branches (gcc 0.3%) were jumps to the one place that takes the frame back.  A return on the usual way does that
itself now, where it is `pop`s alone: `js` 177.7 to 171.0 M, `cp` 171.7 to 164.2 M, both with the next paragraph's, which is as many as gcc's (170.6 and
164.1).  It costs 29 KB of `.text` (0.9%) and 78 KB of unwind tables (21%); `-O1`, `-Os` and `-Oz` keep the jump.

By itself that made `co` 8% slower, and the cause was no return: 27 of 60 random placements of the evaluation loop's blocks, with no other change, had twice
the wrong guesses of where a computed `goto` leads (0.67 instead of 0.29 M in recursive coroutines, 0.50 instead of 0.34 in recursive functions).
57 of the 60 are told apart by one address bit: whether the two ways of `POP_JUMP_IF_TRUE` met in the same 64 bytes as the jump they shared.  Each has a
jump of its own now (`tail-duplication`, 4 KB in the loop), and `co` has 0.42 M in all of 24 layouts (gcc 0.43 to 0.70, mean 0.54).  The loop built by gcc and
by clang into the same program, over 12 such placements, before the pass: 0.31 and 0.55 M in recursive coroutines, 0.48 for v++ and 0.31 with the copies made by hand.

Cycles against the build before the two, 24 layouts, three rounds (standard error in brackets):

| | `tail-duplication` | and the returns | gcc |
|---|---|---|---|
| `nb` | -0.4% (0.3) | -0.4% (0.3) | +2.6% (0.3) |
| `ob` | -0.6% (0.5) | -0.3% (0.5) | +2.1% (0.5) |
| `cp` | -1.6% (0.4) | -1.6% (0.4) | -3.0% (0.4) |
| `js` | -0.2% (0.8) | -3.4% (0.7) | -3.4% (0.8) |
| `co` | -1.4% (1.6) | -1.9% (1.6) | -1.7% (2.0) |
| `lst` | +1.1% (0.6) | +1.3% (0.4) | -0.3% (0.6) |
| mean | -0.5% (0.3) | -1.1% (0.3) | -0.6% (0.4) |

The random functions (`vir-random`) have a small interpreter now, and VIR's own interpreter follows a computed `goto` of C: neither could show what a
pass does to one before.

Then the key of `_Py_dict_lookup`, which was read from the stack for each entry looked at.  Three causes:

- Nothing was guessed of two unknown values compared for equality, so the full comparison, a call, was taken to run on most rounds and the loop
  to need registers that a call keeps.  They are guessed to differ now, as GCC does.  GCC's rule in full made `long_dealloc`, `PyFloat_AsDouble` and `_copy_characters` jump
  more (`lst` 289 to 300 M taken branches): a test for an object by its name (`Py_TYPE(x) == &PyLong_Type`) and one of two fields of a few bits say nothing here.
- A value in its slot in front of a loop is loaded there when the loop has a register for it; the blocks around the rare call, where 16 values are live, said no.
  Only blocks that run on a quarter of the rounds are asked now.
- A join took the places of its values from the way in with the most of them in registers, however rare.  It takes them from the way that most of its runs come by.

The probe has no access to the stack left, but that was worth little: lookups of integers in a dictionary take 0.3% fewer cycles where nothing is compared in full and
2.6% where it is (12 layouts; gcc +4.7% and +5.5% for a miss and a hit by identity, -3.7% in full).  The six programs: -0.1% (0.18%), gcc +0.4% (0.21%) in the same run;
`co` -1.0% and `lst` -0.9%, `nb` +0.5%, the others within the error.  zlib gains more, from the join in `longest_match`: compression at `-6` takes 10% fewer
instructions, 30% fewer taken branches and 2.0% fewer cycles, 0.9% behind clang (3.0% before).

Then `cp`, where gcc still led: by function, 6 of the 7 M cycles between the two were the evaluation loop's, and by bytecode (the line table, with `-g`, once a unit compiled
with `-ffunction-sections` said where its code is) what makes or tests a bool: `CALL_TYPE_1`, `IS_OP`, `POP_JUMP_IF_FALSE`.  Two things:

- gcc goes to another file's variable directly in a program that can be loaded anywhere; v++, as clang, through the offset table, which the linker makes an address of its own but
  not one with an offset.  `-fdirect-access-external-data` (clang's option) is there now, and the `cpython` port asks for it; a build with LTO knows its variables anyway.
- `&_Py_TrueStruct | 1`, which marks a reference that is not counted, is one address, `_Py_TrueStruct+1`, as the variable is aligned (x86-64).  gcc computes the `or`.

Against the build before, 24 layouts, three rounds (standard error in brackets):

| | v++ | gcc | instructions, M: before, now, gcc |
|---|---|---|---|
| `nb` | 0.0% (0.4) | +3.1% (0.3) | 1825, 1801, 1809 |
| `ob` | -0.3% (0.6) | +2.3% (0.5) | 2081, 2063, 2178 |
| `cp` | -1.0% (0.4) | -0.6% (0.3) | 1622, 1607, 1628 |
| `js` | +0.1% (0.6) | -0.3% (0.7) | 1454, 1446, 1403 |
| `co` | -0.9% (0.4) | -0.6% (0.5) | 1390, 1373, 1429 |
| `lst` | -0.4% (0.6) | -0.3% (0.6) | 2779, 2744, 2847 |
| mean | -0.4% (0.2) | +0.6% (0.2) | |

`.text` is 50 KB smaller (0.9% of the program).  Only `js` still runs more instructions than gcc's, 3%.

Then `js`, the one program with more instructions than gcc's (36 M of 1440).  No function of it was far behind, several were a little, by the same small things everywhere:
`digits[n - 1]` of an object's array took an lea and an addition (`address-offsets`); `digits[n++] = x` a shift and a copy (`increment-sink`); and `(1 << n) - 1` a copy of the 1,
because the register allocator counted a use that takes an immediate as one of the register, and kept a constant that an operation writes over for other paths.  Instructions, M:

| | before | now | gcc |
|---|---|---|---|
| `nb` | 1801 | 1793 | 1809 |
| `ob` | 2063 | 2059 | 2178 |
| `cp` | 1609 | 1598 | 1628 |
| `js` | 1440 | 1429 | 1405 |
| `co` | 1373 | 1369 | 1429 |
| `lst` | 2744 | 2741 | 2847 |
| zlib -1 | 1531 | 1509 | |
| zlib -6 | 4734 | 4715 | |
| zlib -d | 451 | 431 | |

The cycles did not follow: +0.2% (0.2) over 24 layouts of the functions.  `cp` was 0.6% (0.2) slower over 72, and -0.3% (0.3) over 40 random placements *within* the evaluation
loop, which an order of the functions leaves as it is: luck of the placement, not the code.  Of the 25 M that `js` has left against gcc, some 6 are `PyUnicode_New`'s (gcc has a path of its own for
ASCII, and writes the bit-fields of a new string with one store of a byte; v++ loads, masks and merges them).

Three things of this branch went again on 2027-01-01, as each was worth less than it cost in code: `field-masks` (nothing, in any of the six), `split-conditions` (0.2% of
the instructions; nothing in SQLite or zlib) and what one comparison says of another in `thread-branches` (0.0 to 0.2%).  `unlikely-arms` had two patterns of its own; it asks
`vir/branch-prediction.cpp` now.  The instructions stay within 0.4%.

37 programs of pyperformance, four rounds of random function orders, before those three went: v++ is 8.6% (standard error 0.6%) faster than main of 2026-12-31, and gcc 9.4% (0.5%), so
gcc is still 0.9% ahead there.  `unpack_sequence` was 12% slower than with main, in every round: an object that is never freed has a negative count, which is guessed to be seldom, so that arm stood behind the loop,
and each small integer unpacked took two jumps more.  `tail-duplication` (`dispatch-copies` before) gives such an arm its own end of the round, as gcc does.  A loop of that alone, 1 M rounds, M:

| | instructions | jumps taken | cycles |
|---|---|---|---|
| main, a list | 2547 | 328 | 491 |
| before | 2512 | 353 | 570 |
| now | 2432 | 273 | 478 |
| gcc | 2670 | 250 | 541 |

The code grows by 0.2% (CPython), 0.4% (SQLite) and 0.2% (zlib), which run as before.

With main of 2027-01-01 merged and the branch reviewed: the same instructions and cycles (-0.0%, standard error 0.2%, 24 layouts, two rounds), and gcc takes 0.8% (0.2%) more
cycles in the same run: 4.4% and 3.4% more in `nb` and `ob`, 1.6% (0.8%) fewer in `js`, within about one standard error in the other three.

Measure a change to the loop over several placements: one build of it is off by up to 8% either way.

Tried and left out:

- `unlikely-arms` knows a count that reached zero by `v - 1 == 0`, and simplification has made `v == 1` of 10,000 of them.  Knowing that form too moves
  each `_Py_Dealloc` call out of the way, and makes `nb` 5.4% slower and the mean 0.9% (0.19%); the last reference is probably released too often for that guess.
- `thread-branches` stops before blocks that only pass a value on are joined, so `_Py_dict_lookup` tests a -1 for being negative.  Joining them between the rounds mends
  that, 2.5 KB less code, but no fewer jumps in `js` and `cp` and 0.3% more instructions in `ob`.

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
