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
2. **Lowering feeds code generation.**  At `-O0` a function is generated as soon as it is lowered, no phase between.
3. **Instantiated bodies on threads.**  The hard one: declarations, types, specializations and the syntax are appended to
   from everywhere.  Needs tables whose records never move, interning that is safe to share, and one owner for each
   specialization while it is completed.  Diagnostics are put in source order at the end.  Bound: 0.68 s.
4. **Bodies written in the unit.**  A function's body is analysed after the declarations, on any thread, where nothing
   before the end asks for its result (`auto`, `constexpr`, a lambda's type).  Attacks the 0.45 s.
5. **The parser ahead of the analysis**, on a thread of its own: at most 0.08 s, and only if 4 leaves it in the way.

Not a step: processes.  They need internal functions to have global names, which can clash with another unit's, and they do
work twice.

## Risks
- A data race is a miscompile that comes and goes: every step runs under TSan in CI.
- One thread must not get slower: atomic operations and sharing are measured at `-j 1` too.
- A build of many files already fills the cores: threads inside a unit are for the last large ones, and take what
  the build leaves.
