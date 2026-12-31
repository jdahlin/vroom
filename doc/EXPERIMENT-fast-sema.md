# Experiment: how close to FTLC on index-cpp

Throwaway code on the branch `hack/fast-sema`; this file is what to keep from it.
index-cpp, C++17, `-O2 -c`, on a shared machine, one or two runs each.  FTLC's own
numbers, at `-O3`: 1.38 s with one thread, 0.48 s with six.

| v++ | seconds |
|---|---|
| one process, one thread | 3.85-3.92 |
| one process, six code generation threads | 2.02 |
| six processes, each a part of the unit | 1.54-1.55 |
| the same, a part with over 1500 waiting instantiations forked in 2 / 4 / 6 | 1.46 / 1.27-1.34 / 1.50 |

The binary is built with ThinLTO, `-march=native` and the front end's internal checks off,
and has the library trait shortcuts below.  Linking the parts takes another 0.06 s.

## Parts
- Each process analyses every declaration and only its share of the bodies; inline
  functions of system headers wait until used.  Each function and variable of the main
  file has one owner; those of internal linkage get global symbols so parts can refer to
  each other's.  Not solved: such names can clash with another unit's.
- At the end of the unit a part may fork: each child takes a share of the waiting
  instantiations.  Closures of functions given away must still be numbered, or the
  names differ between the children.
- The parts link without duplicate definitions, and the program passes its 350 tests.
- It costs CPU: 5.8 s in six parts, 7.0 s with the forks, against 3.9 s in one process.
- The limit is one part, where one function holds a table of 350 lambdas that each
  make another class: 1.06 s alone with four forks, 0.72 s of it the front end.

## Front end, one thread
- One check for each record read: 3 % fewer cycles.  The checks that are left cost 14 %.
- `std::__and_`, `std::__or_` and the library's completeness assertions answered
  directly, with the checks off: 5.76 to 5.37 G cycles; the object is the same.
- Candidates that deduction rejects take 0.36 G ticks, the most a cache of overload
  resolution's winners could save by skipping them; it was not written.
- A bump allocator and huge pages: at most 3 %, not worth it.

## Where one thread's time goes
| Up to | seconds |
|---|---|
| the front end (`-fsyntax-only`) | 0.94 |
| an object at `-O0` | 2.34 |
| at `-O1` | 3.71 |
| at `-O2` | 3.83 |

So the front end is a quarter of `-O2`.  Without it the rest, 2.9 s, is still twice
FTLC's 1.38 s for everything.  With six code generation threads it is half: 0.94 of
1.95 s.  Neither profile has a hot spot: no function has over 2.6 % of the front end,
and `canon_dominated`, the largest at `-O2`, has 5.4 % of that.

## The back end
| | before | after |
|---|---|---|
| `-O0`, one thread | 2.32-2.34 s | 2.01-2.05 s |
| `-O2`, one thread | 3.76-3.79 s | 3.24-3.26 s |
| `-O2`, six code generation threads | 1.90-1.91 s | 1.77-1.82 s |
| `-O2`, six parts, four forks | 1.27-1.34 s | 1.26 s |

What did it, in a build without LTO and with timers:
- `.eh_frame`'s records were sorted by insertion, twice, quadratic in the number of
  functions: 9 % of `-O0`.  `std::sort` gives the same bytes.  A plain defect.
- The inliner's reductions: 46,661 functions are optimized before 5,633 are emitted, and
  74 % of them are an earlier one with other functions' names (`unique_ptr<A>::get`,
  `unique_ptr<B>::get`).  Reusing the result: 2.1 M pass runs become 0.85 M, the passes'
  time 1.68 to 1.47 s, the object the same bytes.  The repeats are small: a third of the
  instructions.
- Emission skips the passes the reduction ran, until one changes something: 0.23 s, the
  text 0.5 % smaller.
- No check of the register allocation (0.05 s) - a safety net gone, not a gain to keep.
- The key made before inlining, from the callees' own keys: no gain, making it costs
  what the inlining did.

What is left of `-O2` there: the reductions 0.96 s, emitted functions' passes 0.77 s,
sema's lowering 0.39 s, register allocation and x86-64 lowering 0.29 s, the assembler
0.08 s.  No template is over 15 ms of the passes, and no pass over 0.4 s.

## Side by side with FTLC 0.5.10
One core, `-std=c++17`, no cache, the program linked.  FTLC's `-c` writes no machine code
(one section, `.ftlc.tu`), so only its links compare; its phases are from `--time`.

| | v++ | FTLC | |
|---|---|---|---|
| read, parse, analyse | 0.97 s | 0.21 s | 4.6x |
| the rest at `-O0` | 1.18 s | 0.13 s | 9x |
| the rest at `-O3` | 2.65 s | 1.21 s | 2.2x |
| whole, `-O0` | 2.15 s | 0.33 s | 6.5x |
| whole, `-O3` | 3.62 s | 1.36 s | 2.7x |
| instructions, `-O0` / `-O3` (v++ without the link) | 23.5 / 41.6 G | 2.9 / 10.3 G | 8x / 4x |
| functions at `-O0` | 40,534 | 9,368 | 4.3x |
| the library's headers alone | 0.08-0.09 s | under 0.01 s | |
| the program's own run, `-O3` | 0.113 s | 0.089 s | 1.27x |

FTLC has a standard library of its own, in the compiler as an analysed image; v++ compiles
libstdc++, whose layers are most of the 40,534 functions.  FTLC's cache of compiled runtime
functions hardly counts: 1.40 s without it.

## Would a precompiled std help index-cpp?
Little.  Its work is the library's templates on its own types.  Timer build, one core, `-O2`:

| What a precompiled std could take | Of | Share |
|---|---|---|
| instantiated classes and bodies that name no type of the program: 170 ms | 960 ms | 18 % |
| functions optimized before inlining whose VIR an unrelated program also has: 13 ms | 934 ms | 1.4 % |

The second row matches functions by content, with callees by name (`HACK_PORTABLE`), against a
program that uses the containers, algorithms and streams on 20 types.  Control: that program with
other declarations in front finds 6,438 of its 6,448 distinct functions, so the keys do carry over.
The same control says that a cache of the project's own earlier compiles would hit nearly always.

## Work whose result is not used
| | Time | Count |
|---|---|---|
| bodies analysed and never lowered (many only answer a constant expression) | 54 of 582 ms | 7,215 of 46,661 |
| functions optimized before inlining and then neither inlined nor emitted | 18 of 930 ms | 18,693 of 46,664 |
| functions called from one place, optimized alone and again in the caller | 452 ms | 17,130 |

The last looks like the one to skip, but is not: left to the caller (`HACK_ONCE=1,225`), the reduction
falls from 0.97 to 0.51 s, the callers' passes rise from 0.77 to 1.60 s, and the compile from 4.02 to
4.85 s.  Small functions are cheaper to optimize before they are copied into large ones.

## Where `-O0` goes, against FTLC
FTLC with symbols is the port's `symbols` feature (`vcpkg install ftlc[symbols]`: `tools/ftlc/ftlc-symbols`,
the same instructions and output as the published binary).  One core, index-cpp:

| | v++ (`-c`) | FTLC (linked) |
|---|---|---|
| instructions | 23.4 G | 2.9 G |
| instructions for each function emitted | 578,000 | 308,000 |
| functions emitted | 40,534 | 9,368 |
| of them libstdc++'s own | 32,504 | |
| of at most 48 bytes | 24,493 | |
| distinct machine code, call targets left out | 5,876 | |
| share: parse and analyse / the rest | 51 / 49 % | 53 / 47 % (16 % not attributed) |

Both spend about half in the front end: there is no single slow stage, v++ does more in each.
The commonest functions are `_Tuple_impl`, `_Head_base`, `get`, `_M_head`, `unique_ptr`'s and
`function`'s layers, 400 to 1,600 of each.  FTLC's library has none of these layers.

Leads that keep the semantics:
1. machine code reused for a function whose VIR is one emitted before but for the symbols: 85 % of the
   functions repeat a shape.  The cache of pipeline results does nothing below `-O2` today;
2. four passes run at `-O0` (`fold-constants`, `slot-forwarding`, `dead-stores`, `address-sink`): 136 ms of the timer build;
3. the bodies of those layers in the front end: each is still instantiated, since its errors must be reported.

## An image of every standard header
`<bits/stdc++.h>`, C++17, in the prototype: made in 0.2 s, 130 MB (C++20 163 MB, C++23 173 MB); one
for each edition and level tried.  A file of three headers: 45 to 20 ms.  index-cpp: the same time with and
without (2.0 s, 3.2 s) and the same object.  Not usable for any file yet: macros of headers that were
not included are defined (`assert`, `INT_MAX`); names were not tested properly.

## `-O0`: a repeated function takes the earlier one's code
A function whose VIR is one compiled before, but for the symbols it names, copies that one's items
(`hack_shape_key`, `x64_hack_chunk_save`, `x64_hack_chunk_replay`).  Its header is made anew, and its
symbols and its number are put in.  What is not understood is compiled as before: `-g`, landing pads, inline
assembly, a switch, target attributes, a symbol first named after the key was taken.

index-cpp, one core:
- 27,452 of 40,534 functions are replayed; 33,049 have a key, 5,597 of them the first of their shape.
- 23.7 G to 22.2 G instructions, 10.7 G to 10.1 G cycles; best of five 2.07 to 1.96 s, on a busy machine.
- The object is the same byte for byte, and so are those of 1,186 files of `test/cxx/run` (every fourth).
  16 more did not compile, with or without.

Less than hoped (0.2 s).  A replayed function is small, and still paid for: its inlining scan and its assembly.
What is left behind the front end, in the timer build: 210 ms lowering of the 13,082 others, 110 ms of passes for
them, 82 ms looking for calls to inline in all, 138 ms in the assembler, 93 of it parsing text (prologues, `.cfi_*`,
`.size`), 39 ms finishing.  The bytes a shape assembles to could be kept as well.

### ... and its assembled bytes
The first replay of a shape keeps what assembling it added: bytes, fixups, `.cfi_*` rows, size
(`hack_assembling_end`); later ones copy that (`hack_assembled_add`).  A function with a jump inside has several
fragments and is assembled as before (358 shapes).  Timer build: assembling the chunks 138 to 105 ms, of
which text 93 to 63 ms.  Six interleaved runs, best and median: off 2.02, 2.05 s; items 1.93, 1.96 s; items and
bytes 1.89, 1.93 s.  23.6 G to 21.6 G instructions.  Objects identical: index-cpp and the 1,186 files above.

Looking for calls to inline is not the 82 ms it seemed: at least 45 ms is inlining `always_inline` functions, which `-O0`
must do.  Leaving early where there is none gives 6 ms.

No test suite has run on this branch.

## The front end again, one core
0.93-0.95 s of `-fsyntax-only`, 10.5 G instructions; FTLC's whole `-O0` build has about 2.5 G.  Flat: no function has
over 2.2 %.  Half is at the end of the unit (`define_used`): the bodies of 52,853 functions, beside 66,968 classes.

| Tried | Result |
|---|---|
| the heap in huge pages (kept) | 0.95 to 0.92 s, `-O0` 1.91 to 1.88 s; a small file the same time, 11 MB more |
| huge pages for each large table too | slower: 0.98 s |
| v++'s code in huge pages, copied at start | L1 instruction TLB misses 52 M to 0.6 M, no time |
| a type substituted again with equal arguments, found across substitutions | 125,000 of 618,000 misses, but 12 ms in all |
| more inlining between files (`-import-instr-limit=300`, `1000`) | 1 % |
| less of it (20) | 20 % slower |

The processor waits for instructions half the time (FTLC the same: 56 %), for data a fifth.
So the work is not repeated and not held up by memory management: there is much of it, spread over much code.

Six parts without forks link and pass the 350 tests: `-O0` 1.31 s and 0.26 s to link, `-O2` 1.42 s and 0.06 s.  Five
parts take 0.6-0.7 s at `-O0`, the one with the table of 350 lambdas 1.30 s.  With forks nothing linked this time: a
part refuses the address of a static variable of another's function, or definitions are missing.
The 1.26 s above was not reproduced.

## `-O0` by phase, against FTLC
v++ 1.89-1.93 s without linking, 21.6 G instructions; FTLC 0.33 s with it, 2.9 G.  v++'s shares are samples of a
build with frame pointers, laid on 1.89 s; FTLC's are its `--time`.

| Phase | v++ | share | FTLC |
|---|---|---|---|
| parsing | 0.08 s | 4.3 % | 0.01 s, lexing and preprocessing |
| analysis: declarations as written | 0.37 s | 19.4 % | 0.20 s, with the next and its parsing |
| analysis: bodies at the end of the unit | 0.46 s | 24.2 % | |
| lowering to VIR | 0.31 s | 16.4 % | 0.04 s |
| code generation and assembly | 0.59 s | 31.4 % | 0.08 s |
| driver and the rest | 0.08 s | 4.3 % | 0.003 s, the object |

In code generation: optional-looking passes 5.4 % and value numbering 0.8 %, inlining 3.4 %, register allocation 4.2 %,
stack slots 1.9 % (`slots_pack` alone 1.45 %), printing 1.7 %, committing chunks 5.2 % (3.2 % assembling text).
In lowering: mangling 3.0 %, constant evaluation 1.4 %, value numbering 0.9 %, `asked_of` 0.95 % and
`SymbolAttributes::merge` 0.6 % in themselves; the rest is spread.

### Cuts at `-O0`, one core
| | best of six | instructions | text |
|---|---|---|---|
| before | 1.88 s | 21.64 G | 5.45 MB |
| no slot packing, `asked_of` without copies (kept) | 1.80-1.83 s | 21.21 G | 5.48 MB |
| ... and no slot-forwarding | 1.80 s | 20.92 G | 5.56 MB |
| ... or no dead-stores | 1.82 s | 21.07 G | 5.56 MB |
| ... or no fold-constants | 1.81 s | 21.05 G | 5.67 MB |

The passes are left in: each gives 0.01-0.03 s, within the noise, and two are marked required.  (address-sink and the
rest were measured on a busy machine and say nothing.)  The 350 tests pass with each.
The split over processes, `HACK_LOWER=N` and `Ne`: `PLAN-parallel-pipeline.md`.
Lowering on real threads, `HACK_THREADS=N`: 1.35 s with six threads for it and for code generation, same bytes from any
number (the same plan).

## Again with the latest of both
FTLC 0.5.10 (still its last release), `main` at `89c0fddabb`, and this branch with that `main` merged; `main` and the
branch built with the same flags (ThinLTO, `-march=native`).  index-cpp compiled and linked, best of seven interleaved
runs (medians within 2 %); six cores is `HACK_THREADS=6 -fvcc-threads=6` and `-j 6`.

| | `main` | this branch | FTLC | branch / FTLC |
|---|---|---|---|---|
| `-O0`, one core | 2.89 s | 1.84 s | 0.33 s | 5.5x |
| `-O0`, six cores | 2.41 s | 1.36 s | 0.24 s | 5.7x |
| `-O2`, one core | 4.34 s | 3.14 s | 1.36 s | 2.3x |
| `-O2`, six cores | 3.26 s | 1.56 s | 0.44 s | 3.5x |
| CPU, six cores, `-O0` / `-O2` | 3.02 / 4.48 s | 2.12 / 3.52 s | 0.40 / 1.57 s | 5.3x / 2.2x |
| the program's size, `-O0` / `-O2` | 11.66 / 3.71 MB | 11.69 / 3.70 MB | 2.56 / 2.42 MB | |
| its own run, `-O0` / `-O2` | 0.43 / 0.11 s | 0.43 / 0.11 s | 0.26 / 0.09 s | 1.6x / 1.3x |

With the object written while functions are generated (`PLAN-parallel-pipeline.md`), six cores: `-O0` 1.27 s and `-O2` 1.49 s
with the link, against 0.24 and 0.44 s: 5.3x and 3.4x.

## Instantiated bodies on threads
index-cpp on six cores, linked: `-O0` 1.27 to 1.02 s, `-O2` 1.49 to 1.25 s, the same bytes; FTLC 0.24 and 0.44 s.  Peak memory
849 MB against 514.  What was done, checked and left: `PLAN-parallel-pipeline.md`.
