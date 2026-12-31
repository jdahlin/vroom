# Plan: one translation unit on all cores

Goal (owner, 2026-12-31): threads through the whole pipeline, measured, so that a large unit keeps every core busy.
Status: a prototype with processes on `hack/fast-sema` gives the bounds below; nothing here is built with threads but
code generation (`-fvcc-threads=N`).  All numbers: index-cpp, `-O0 -c`, six cores, a shared machine, best of four.

## What the prototype shows
`fork` stands in for threads: a child has everything made so far and shares nothing after.  Each function has one
owner (its place in a list, modulo the processes); what is only found later is made by each that uses it, and the
linker keeps one.  All variants link and pass index-cpp's 350 tests.

| Split | seconds | CPU | cores busy |
|---|---|---|---|
| none | 1.80 | 1.70 | 17 % |
| after the analysis: lowering, code generation, assembly | 1.16 | 2.02 | 32 % |
| before the bodies the end of the unit instantiates | 0.94 | 2.76 | 53 % |
| FTLC, one thread / six, with its link | 0.33 / 0.24 | | 19 % at six |

Cores busy, each 50 ms, the last split: nine times 1, then 4.4 6 6 5.9 6 5.9 5.7 6 5 1.2.
- What is behind the split fills six cores.  What limits it is the 0.45 s in front of it: parsing (0.08 s) and the
  declarations with the bodies written in the unit (0.37 s).
- The early split costs 1.06 s of CPU more than one process: classes and functions several processes instantiate, and
  copied pages.  Threads that share the tables would do each once: at best 0.45 + 1.35 / 6 = 0.68 s.
- `-O2`: 1.11 s against 3.25, but the program is slower (0.156 against 0.108 s for its tests, one run): a function is
  inlined only in the process that has it.  With one table of functions that goes away.

## Steps
Each is measured by core use over time (`perf script`, 50 ms) and total CPU, and kept only if the output is the same
bytes for any number of threads.

1. **Lowering on threads.**  Shared today: the symbol table and the work lists of `Lowering`, the back end's symbols,
   types and constants made while lowering, closure numbers.  First number closures and give symbols in one order, then
   one `Lowering` a thread, its new symbols merged in declaration order.  Bound: 1.80 to 1.16 s.
   *Prototype done* (`HACK_THREADS=N`, with the back end's own `-fvcc-threads=N`): see "Lowering on threads" below.
2. **Lowering feeds code generation.**  At `-O0` a function is generated as soon as it is lowered, no phase between.
   *Prototype done, but at the other end*: lowering and code generation each fill six cores already, so what was worth
   overlapping is code generation and writing the object.  See "Writing while generating" below.
3. **Instantiated bodies on threads.**  The hard one: declarations, types, specializations and the syntax are appended to
   from everywhere.  Needs tables whose records never move, interning that is safe to share, and one owner for each
   specialization while it is completed.  Diagnostics are put in source order at the end.  Bound: 0.68 s.
4. **Bodies written in the unit.**  A function's body is analysed after the declarations, on any thread, where nothing
   before the end asks for its result (`auto`, `constexpr`, a lambda's type).  Attacks the 0.45 s.
5. **The parser ahead of the analysis**, on a thread of its own: at most 0.08 s, and only if 4 leaves it in the way.

Not a step: processes.  They need internal functions to have global names, which can clash with another unit's, and they do
work twice.

## Lowering on threads: what the prototype does
- One `Lowering` is the registry: it alone makes symbols, tables and the lists of what is left to do.  A worker has a
  `Lowering` of its own for the function it is at, and asks the registry under one lock.
- Append-only, published by an atomic store, read without a lock: the symbols of functions, the queue of functions to
  lower, each worker's log of finished bodies.  Interned types and kept constants have a second, small lock, and each
  worker its own note of the types it has seen.  Names are mangled outside the lock.
- What a worker cannot do (static locals, diagnostics) it gives up, and the registry lowers that function afterwards:
  50 of 45,384 in index-cpp.
- The order: one walk over the finished bodies from the symbols made before the threads ranks symbols and strings.  The
  output, the order functions are reduced in and the numbered names (`.L.str.N`, `.LCPIn_k`) go by rank.

index-cpp, best of six on a shared machine, cores 2-7:

| lowering + code generation threads | `-O0` | CPU |
|---|---|---|
| 1 + 1 | 1.83 s | 1.82 s |
| 2 + 1 | 1.72 s | 1.87 s |
| 4 + 1 | 1.66 s | 1.92 s |
| 6 + 1 | 1.64 s | 1.96 s |
| 1 + 6 | 1.53 s | 1.90 s |
| 6 + 6 | **1.35 s** | 2.06 s |

`-O2`: 3.13 s to **1.55 s** (6 + 6), the program as fast as before (the process split made it slower).  Lowering itself: about
310 ms on one thread, 66 ms on six, 5-7 ms of it waiting for the lock.  1.35 s is short of the 1.16 s bound: about
0.9 s before lowering and 0.17 s after code generation (the object) are on one core.

Same bytes from 1 to 6 threads: index-cpp at `-O0` (50 of 50 runs on six) and `-O2` (15 of 15), its 350 tests pass.  Of
the 4,809 tests of `test/cxx/run`, on 1 and on 4 threads: 70 are refused by both, 4,731 give the same bytes, 8 differ and
exit with 0 either way.  (Later: 2 differ.)  They are not yet explained one by one; the likely cause is that whether a constant variable
is folded depends on what was lowered before it.  **To solve before this is real code**: such an answer must not depend
on the order.

Found on the way: `block_bytes` (where a block's stack slots are proposed) is not reset for each function, so a frame
depends on the function lowered before it.  `main` has it too.

Not done: ThreadSanitizer, `-g`, Windows, wasm, and precompiled headers with it.

## Writing while generating: what the prototype does
- The final order is a walk from the functions that must be written, depth first through what each names; data and strings
  follow as met, each with the functions it names.  It needs a function's references only once that function is generated,
  so one thread writes the object along that walk while the others generate.  Where the next function is not there yet it
  generates one itself.
- Functions wait on a stack, the first one named on top, so that the threads go about the way the writer goes.
- The order of the output no longer depends on the whole unit being generated.  index-cpp: 44,335 of 44,335 chunks written
  on the walk.  Not used with `-S`, `-g`, or for other targets than x86-64 ELF.
- Between lowering and generation: 3,033 names are sorted instead of 49,249.

| index-cpp, six cores, compiled and linked | before | with it | FTLC |
|---|---|---|---|
| `-O0` | 1.36 s | **1.27 s** (1.23 s without the link) | 0.24 s |
| `-O2` | 1.56 s | **1.49 s** | 0.44 s |

One core: unchanged, 1.84 and 3.15 s.  Of the 1.23 s about 0.94 s is the front end on one core, some 0.05 s the assembler's
last pass and the ELF file.

**A bug of the first version, found and fixed here**: the walk took the roots by name, so `_GLOBAL__sub_I_x` ran before the
template variables that it uses.  1 and 4 threads agreed, which was all that was compared.  Now each program is also compared
with one compiled without threads.

The 4,810 tests of `test/cxx/run`, without threads, on 1 and on 4:

| | `-O0` | `-O2` |
|---|---|---|
| same bytes on 1 and 4 threads, same behaviour as without | 4,736 | 4,735 |
| refused by all three | 70 | 70 |
| other bytes on 4 than on 1, same behaviour | 2 | 3 |
| prints uninitialized values, differs from run to run | 1 | 1 |
| template variables initialized in another order ([basic.start.dynamic]/1 leaves it open) | 1 | 1 |

## Risks
- A data race is a miscompile that comes and goes: every step runs under TSan in CI.
- One thread must not get slower: atomic operations and sharing are measured at `-j 1` too.
- A build of many files already fills the cores: threads inside a unit are for the last large ones, and take what
  the build leaves.
