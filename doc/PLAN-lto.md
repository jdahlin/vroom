# Link-time optimization

Status (2026-12-29): L1 is done, and L2 to L4 for C++ and Rust on ELF targets: `v++ -flto` and `vlink` compile units at link time, and small functions are inlined across files.  For C and for other object formats `-flto` still warns that nothing is optimized at link time.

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

- **C is not inlined on VIR.**  The C walker inlines while it reads the syntax tree, which a function from another file
  does not have.  C functions have to be saved as VIR and go through `vir/inline.cpp`
  ([PLAN-vir-inline.md](PLAN-vir-inline.md), I3 and I4).  Without it CPython gains nothing: this is the largest step.
- **References.**  A function names symbols, strings, tables, labels, signatures and `asm` by the unit's own numbers.
  They hold in a unit read whole (L2); in a function that another unit takes they are renumbered, and a `static` it
  refers to needs a name that is unique in the program (L4).
- **Lowering asks the front end** (`cc::Unit`, `SymbolInfo`) for sections, visibility, target features and options.  What it asks
  has to be in the object, and functions with different options must not be inlined into each other where it matters.
- **Alias tags** are numbers of one unit: across units they are renumbered by type, or dropped.
- **Definitions that differ** between copies of one inline function, symbol interposition with `-fPIC`, `asm` at file level that
  names a `static`, and `__attribute__((used))`.

## Steps

| Step | What | Done when | Status |
|---|---|---|---|
| L0 | Measure what link-time optimization gives CPython with clang and gcc | the table is here | open; needs the native CPython port (TODO.md, "CPython 3.13 on x86-64 Linux") |
| L1 | The binary form of VIR | every unit of `vtest vir` goes through it; damaged input is refused | done |
| L2 | A compiled unit as bytes, and read back; code generated from it is the same as without | `vtest unit-reread`: the objects of the C++ run programs are the same bytes | done for C++ and Rust (`-fvir-reread`); C has no VIR before code generation: with L5 |
| L3 | `v++ -flto` and `vlink`: the unit in an object file with a header that refuses another compiler's and damaged ones, the options it was compiled with, and source locations for `-g`; VIR objects, also in archives, compiled at link time, nothing taken across files; mixed with native objects | zlib and Stockfish build and pass; output the same for every `-j` | done for C++ and Rust, but zlib, which is C and so waits for L5: Stockfish through its port is the same bytes as without `-flto` |
| L4 | Summaries and functions taken across files, for C++ | a run test and a shape test across two files; Stockfish measured | done: `driver-link-time`, and the table below |
| L5 | C's functions inlined on VIR | PLAN-vir-inline's I4 | open |
| L6 | What only the whole program shows: functions nothing outside sees, dead functions and parameters, one implementation of a virtual function | measured each | open |
| L7 | A cache of generated units, and `vbuild` | a build after one changed file is within clang's ThinLTO's time | open |
| L8 | Windows x64: COFF objects and the PE linker, `/GL` and `/LTCG` | the MSVC table | open |

L2 is in `frontend/c/unit-records.cpp` (the unit's tables), `codegen/gen/function-builder.cpp` (the function store) and
`codegen/built-unit.cpp` (both, and `-fvir-reread`).  It is read in the process that wrote it: the options and what
tells a location's file and line are handed over, not written, and only the VIR part is checked for damage.

L3 is `codegen/link-unit.cpp` (the object: a symbol table for `ar`, `nm` and the linker, and `.vroom.unit`),
`driver/link-time.cpp` (the unit's compile run again from the words of its command line, with the unit in place of the source) and
`ld/link-units.cpp`.  The linker links twice: once to see which objects are in the link, then, with those that held units
compiled, from the start, until none is left; so what the made code refers to (`memcpy`) takes its archive member as ever.
Only functions and symbols something reaches are written, and zeros are squeezed out (`common/zero-squeeze.h`): Stockfish's
`search.o` is about 370 KB (native 151 KB, clang's `-flto=thin` 171 KB), was 1.9 MB.  `-march=native` means the machine that links.  Tests: `vtest unit-reread` (12,688 link-time objects
and reread ones are the same bytes as direct ones) and `driver-link-time` (programs, archives, mixes, any number of threads, and what
is refused).

L4 is `codegen/link-exports.cpp` (what a unit offers, and the copies in the units that take it) and `TakesDecision` in
`driver/link-time.cpp`.  `v++ -c -flto` does the first half of the inliner's work (`virbuild_functions_reduce`) and
writes the functions as they are then, so the link does not do it again; beside the unit is a table of its functions
of a cost up to 90, readable without the unit.  From these tables, on one thread, the link decides who takes what; a
function reached only through a taken one has to be smaller at each step.  A `static` that a copy names gets a hidden
name of its own (`NAME.vroom.N.HASH`).  Units compiled with different options (but for `-I`, `-D`, `-W` and the like)
take nothing from each other, nor does a unit take a function with `asm`, a label's address or variable arguments.

#### Stockfish 2026-12-29

x86-64, its own options (`-O3 -msse4.1 -mpopcnt`), `bench 16 1 10`, 359,960 nodes in all; the least user cycles of 5
runs on a loaded machine (3% apart is noise); `processor` is compiling and linking together.  libc++, but gcc's libstdc++.

| | `.text` | objects | G instructions | G cycles | processor, G instructions |
|---|---|---|---|---|---|
| v++ | 489 KB | 79.7 MB | 6.752 | 3.0 | 70 |
| v++ `-flto` | 515 KB | 2.5 MB | 6.733 | 3.0 | 71 |
| clang 23 | 420 KB | 79.6 MB | 5.466 | 2.6 | 132 |
| clang `-flto=thin` | 426 KB | 1.7 MB | 5.436 | 2.7 | 143 |
| clang `-flto=full` | 422 KB | 1.7 MB | 5.430 | 2.5 | 141 |
| gcc 15 | 661 KB | 79.8 MB | 5.295 | 2.6 | 170 |
| gcc `-flto` | 516 KB | 4.7 MB | 5.308 | 2.8 | 153 |

Link-time optimization gives no compiler more than 1% of this program's instructions: its hot code is one file and headers.  What is
left between v++ and clang (23% of the instructions, 17% of `.text`) is there without it.  `.text` grows by 25 KB:
about 9 KB are functions that nothing calls any more (L6), the rest small functions inlined where the program
seldom is.  The objects are 1.5 times clang's.

L5 does not need L2 to L4 and can go beside them.
