# 08: vroom's back end today, measured

## Summary
1. `-O0`, joined Stockfish (AVX2): 1.55-1.67 G behind the front end, FTLC 0.32 G. SQLite: 2.85 G (one file; agent 01's 3.62 G is two). **About 10,000 instructions for each VIR instruction lowered**, FTLC 1,300-1,500.
2. No stage dominates `-O0`. Building VIR is 28 % on Stockfish, allocation 13-21 %, passes 13-22 %, encoding and object 11-17 %, selection 9-11 %, records 4-6 %, `slots_pack` 5-8 %.
3. **On Stockfish building VIR alone (0.44 G) costs more than FTLC's whole `-O0` back end (0.32 G).** It lies in front of `FunctionBuilder`, which the proposed plan keeps.
4. `-O0`'s cost is per instruction, not per function: an empty function costs 62,000, each further VIR instruction 10,000.
5. Stockfish `-O2`, 23 files: 6.17 G (2g branch), 8.79 G (main). Repeated work is 1.16x there and 1.6x at `-O0`; the rest is cost for the same work.
6. The plan's counts are right (127 k runs, 16.4 M looked at, 136 visits, 14.1 k `finish`). **Its conclusion is not: the 9 of 10 runs that change nothing cost 27 % of pass time; the runs that change something cost 73 %.**
7. `Editor::finish` is 0.70 G gross on Stockfish `-O2`, 2.67 G on SQLite, so "at most 0.37 G" is not a ceiling.
8. The trial's gate of 1.3 G: passes and inlining at `-O1` are 3.47 G. Without any no-change run and any `finish` 2.0 G are left.
9. Evidence against a full rewrite: small repairs on the 2g branch took main's SQLite `-O2` from 21.6 to 15.7 G in about a week, with no new representation.
10. `-g` at `-O0` nearly doubles the compile of SQLite (3.38 to 5.91 G), more than any stage here.

## Method, binaries, headers
2027-01-02, Ryzen 7 9700X, `perf stat -e instructions:u`, one core. G and M are user instructions. All numbers are MEASURED unless marked.

| Name here | What |
|---|---|
| **2g** | `R/build/research/bin/v++`, branch optimizer-2g, 2410c1f28f, without #2365: C still through the walker |
| **main** | copy of a build of main with #2365 (md5 9b382ee3) plus a 5-line change in `assembly-constraint.h`: C through `c/lower` |

- Inputs: Stockfish 03e2748, 23 files ("apart") or one file that includes them ("joined"); SQLite 3.50.4 (C, one unit); tramp3d-v4 (C++98, libc++).
- "Back end" is the compile minus `-fsyntax-only`, so it contains the front end's lowering to VIR.
- Stages come from `perf record --call-graph dwarf`, one sample per 0.5 M (`-O0`) or 5-10 M (`-O2`). On SQLite `-O0` about a tenth of the samples were lost: use its shares, not its M.
- Pass counts and costs: gdb breakpoints on `vir::pass_run` and a hardware counter on the process, all 23 files. Scripts in `R/build/research/tmp/08-our-backend-today/` (`g.py`, `g2.py`, `st0.py`, `env.sh`).
- A second 2g build (d9c3f56e, rebased on #2365) gave 2.43 / 6.11 / 6.31 / 6.53 G on Stockfish. It is not used otherwise.

**Headers decide the front end's number.** `-fsyntax-only`, 23 files, 2g, same defines:

| Library | Intrinsics | G |
|---|---|---:|
| `-stdlib=vroom` (`R/src/headers/cxx`) | vroom's (`R/src/headers/x86`, two `_MM_PERM_*` by `-D`) | **15.89** |
| `-stdlib=vroom` | clang's | 31.19 |
| default (libstdc++) | clang's | 56.89 |

- All Stockfish numbers below use row 1. Row 3 is agent 02's 56.9 G; row 1 is agent 01's 15.88 G. Joined: 1.86 G.
- I could not reproduce the plan's 14.04 G. INFERRED: a trimmed copy of the intrinsics, as `prior/RESEARCH-stockfish-avx2.md:349` describes.
- SQLite and tramp used the resource headers of a main build (`measure-main/build/cmake/vcc/resource`).

**Is subtracting `-fsyntax-only` sound?** Nearly. Profiled at `-O2`, apart, the front end is 16.2 G with `-c` and 15.9 G alone. Of the difference, `TokenStream::enter_builtins` (84 samples, 0.4 G) runs only with `-c` and is counted as back end. So the back end is overstated by up to 0.3-0.4 G apart, and hardly at all joined.

## 1. -O0 in detail
### Totals

| | fns | VIR insns lowered | machine insns | `.text` bytes | back end G | per VIR insn | per machine insn | per text byte |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Stockfish joined, main | 2,435 | 116,767 | 101,354 | 446,386 | 1.67 | 14,300 | 16,500 | 3,700 |
| Stockfish joined, 2g | 2,435 | 119,029 | | | 1.55 | 13,000 | | |
| Stockfish apart, main | 4,184 | 149,308 | | 541,656 | 2.57 | 17,200 | | 4,800 |
| SQLite, main | 2,547 | 294,239 | 214,884 | 894,983 | 2.85 | 9,700 | 13,300 | 3,200 |
| tramp3d, main | 10,924 | 302,841 | | | 5.78 | 19,100 | | |
| FTLC, joined / SQLite (findings 01) | | 207,000 / 529,000 | | | 0.32 / 0.69 | 1,500 / 1,300 | | |

Small functions with mangled names, as in tramp3d, cost twice as much per instruction as C. Instructions of the two compilers' representations are not the same unit of work.

### Stages (share of the back end; samples x 0.5 M)

| Stage | Joined 2g, M | Joined main, M | | SQLite 2g, M | SQLite main, M | |
|---|---:|---:|---:|---:|---:|---:|
| Front end builds VIR (tree walk, builder, names) | 436 | 439 | 26 % | walker, in the last row | 310 | 12 % |
| ... names mangled | 69 | 66 | 4 % | 0 | 0 | |
| `FunctionBuilder::finish`, save | 26 | 38 | 2 % | | 109 | 4 % |
| Inlining of `always_inline` | 39 | 60 | 4 % | | 85 | 3 % |
| Passes | 211 | 255 | 15 % | 690 | 565 | 22 % |
| Register allocation | 229 | 222 | 13 % | 574 | 526 | 21 % |
| ... liveness / assignment / rest | 69/112/49 | 58/108/56 | | 161/333/80 | 151/282/93 | |
| `slots_pack`, frame colouring | 73 | 80 | 5 % | 230 | 193 | 8 % |
| Selection: VIR to records | 96 | 96 | 6 % | 216 | 209 | 8 % |
| Analyses in front of it | 42 | 45 | 3 % | 80 | 82 | 3 % |
| Record clean-ups, print, commit, LSDA | 100 | 103 | 6 % | 129 | 102 | 4 % |
| Encoding and object | 260 | 291 | 17 % | 310 | 285 | 11 % |
| ... **text of instructions, parsed** | 99 | 119 | 7 % | 83 | 91 | 4 % |
| ... text of directives (`.cfi`, `.uleb128`, labels) | 56 | 60 | 4 % | 24 | 15 | 1 % |
| ... records to bytes | 50 | 63 | 4 % | 108 | 101 | 4 % |
| ... fixups, symbols, relocations, sections | 31 | 31 | 2 % | 48 | 48 | 2 % |
| Unit: rounds, symbols, queues, data (SQLite 2g: and the walker) | 40 | 42 | 3 % | 574 | 75 | 3 % |
| Sum | 1,551 | 1,669 | | 2,801 | 2,539 | |

- **Flat profile.** Top 5/10/20/50 functions of the back end: 15/24/34/53 % (joined), 25/34/46/66 % (SQLite).
- **Largest single functions**, joined / SQLite: `slots_pack` 4.2/6.9 %, `canon_dominated` 3.6/7.3 %, `x64_vir_fixed_registers_get` 2.5/4.1 %, `alloc_insn_assign` 2.5/3.6 %, `slot_forwarding_run` 2.2/2.6 %.
- **Parsed text costs more than records** on Stockfish: 179 M for the minority that goes as text (findings 06: 22 % of instructions in an AVX2 file), 63 M for the rest.
- `strcmp` and `strncmp` are 3 % of the joined back end (100 of 3,338 samples, mostly `as::x64_i_avx` and `x64_insn`) and 1.3 % on SQLite. Findings 06 has 0.1-0.4 % for other input.

### Fixed and marginal cost
Generated C, 2g and main within 2 %:

| Input | Back end M | Per function |
|---|---:|---:|
| 5,000 empty functions | 309-311 | 62,000 |
| 1,000 functions, 103-105 VIR insns each | 994-1,013 | 1.0 M |
| 1,000 functions, 455-458 VIR insns each | 4,519-4,599 | 4.5-4.6 M |

So: 62,000 per function plus 10,000 per VIR instruction. Per-function set-up and zeroing is at most 0.15 G of Stockfish's 1.67 and 0.16 G of SQLite's 2.85. It is half of FTLC's whole budget, but not where our cost is.

### How often a function is walked at -O0 (gdb, main)

| | Stockfish apart | SQLite |
|---|---:|---:|
| Rows run per function (VIR passes among them) | 12 (8) | 12 (8) |
| Pass runs that change something | 9 % | 13 % |
| VIR instructions looked at by passes, per one lowered | 8.3 | 8.2 |
| `canon_dominated`: full copies per function | 2.4 | 3.0 |
| ... instructions copied per one lowered | 3.5 | 4.0 |
| `cfg_build` / `successors_build` / `dominators_build` per function | 9.2 / 4.8 / 4.0 | 10.1 / 6.9 / 4.0 |
| `slots_escaping` calls per function | 2.8 | 2.9 |

Lowering and allocation then walk again: atomics, copies, uses, loops, jumps, webs, liveness backwards, assignment forwards, stores, edges, slots, block layout, body, record clean-ups, print, commit (`arch/x64/vir/function.cpp:535`, `vir/register-allocation/`).

### Each row at -O0 (main, `-fvir-passes=time`; joined / SQLite)

| Row | M | Runs that change | Why it is there (`codegen/vir/pass-table.cpp`) |
|---|---:|---:|---|
| `canon` | 38 / 89 | all | required: constants and values numbered in order |
| `x86-population` | 0 / 6 | 0 / 0 | popcount without POPCNT |
| `math-calls` | 15 / 14 | 21 / 0 | `sqrt`, `fabs` in place, as clang |
| `slot-forwarding` | 58 / 100 | 413 / 26 | required: a load of what was just stored |
| `dead-stores` | 45 / 61 | 511 / 26 | required: "lowerings rely on no such store being left" |
| `fold-constants` | 78 / 219 | 814 / 1,938 | folds as clang's IR builder does |
| `address-sink` | 36 / 117 | 300 / 630 | makes one address operand |
| `x86-vector-elements-below-o2` | 5 / 11 | 7 / 0 | vector lanes |
| `constant-questions` | 2 / 3 | 0 / 0 | `__builtin_constant_p`, `object_size` |
| `float-extremes-below` | 3 / 7 | 0 / 0 | minimum and maximum |
| `late-errors` | 2 / 7 | 0 / 0 | errors known after inlining |
| `switch-tree` | 1 / 23 | 1 / 35 | switches into branches |

Left out with `-fvir-passes=-NAME`, whole compile: without `fold-constants` SQLite -143 M and text +2.1 %; without `address-sink` -119 M and text +0.3 %; without `math-calls` -11 M, text the same. On Stockfish -53, -38 and -13 M. The required rows cannot be left out.

### Structural, or skippable

| Work at -O0 | M joined / SQLite (main) | What removing it takes |
|---|---:|---|
| `fold-constants`, `address-sink`, `math-calls` | 129 / 350 (net 104 / 273) | **Skippable**: fold in the builder, match addresses in selection |
| `slot-forwarding`, `dead-stores` | 103 / 161 | On SQLite 26 of 2,547 functions change. Skippable once no lowering relies on `dead-stores` |
| `slots_pack` | 80 / 193 | **Skippable** if a larger frame is accepted, or colour by lexical scope |
| Rows for a rare operation (6 rows) | 13 / 57 | **Skippable** with a bit set by the builder |
| Instructions and directives as text | 179 / 106 | Records for AVX, CFI and LSDA. Local, no new representation |
| `canon`, `finish`, save | about 110 / 200 | Structural: a pass's output is a renumbered copy |
| Liveness, webs, loops, edges | 114 / 244 | Structural: one allocator serves all levels. FTLC has a one-pass scan for `-O0` |
| VIR to records to items to bytes | about 210 / 310 | Structural: a path straight to bytes |
| Lowering in the front end | 439 / 310 | Not in the back end: tree walk 307, names 66, builder 66 |

INFERRED: all skippable rows and text together are about 0.5 G of 1.67 (joined) and 0.8 G of 2.85 (SQLite). That gives about 1.2 and 2.0 G. Coming near 0.32 and 0.69 G needs the structural rows *and* a cheaper lowering.

### Memory and caches

| main | RSS MB | Page faults | Cycles:u G | L1d / L1i / branch misses M |
|---|---:|---:|---:|---:|
| SQLite `-fsyntax-only` | 81 | 17,166 | 0.22 | 4.5 / 3.4 / 1.6 |
| SQLite `-O0` | 125 | 27,963 | 1.31 | 17.8 / 11.7 / 13.8 |
| SQLite `-O2` | 153 | 34,018 | | |
| Joined `-fsyntax-only` / `-O0` / `-O2` | 53 / 84 / 84 | 16,275 / 30,509 / 31,675 | - / 1.44 / 3.79 | `-O0` 16.5 / 28.9 / 10.7; `-O2` 44.2 / 34.5 / 46.8 |
| 23 files `-fsyntax-only` / `-O0` / `-O2` | 56 / 93 / 97 | 106,942 / 118,226 / 120,375 | | |

The back end adds 11,000-14,000 faults at `-O0`. System time is 0.01-0.03 s for one unit. Kernel instructions could not be counted (`perf_event_paranoid` 2).

### Debug info
`-O0 -g` against `-O0`, main: SQLite 3.38 to 5.91 G (+2.5), joined 3.53 to 4.70 G (+1.2). In the SQLite profile (inclusive, overlapping): `codegen::debug_locations_build` 0.83 G, of which `vir::alloc_check_run` 0.63; `x64_function_print` +0.79 G; `vsnprintf` 0.36; `codegen_debug_location_get` 0.32; `snippet_assemble` +0.44. So line rows and locations are text, printed and then parsed. An `-O0` budget without `-g` misses how `-O0` is mostly used.

### What our -O0 must do that FTLC's need not
From our sources; for FTLC see findings 01 and 02.
- **Relocatable objects**: symbol, group and relocation tables; ELF, COFF, Mach-O, wasm. FTLC writes the program.
- **Linkonce groups**: 1,713 functions dropped by the linker on Stockfish, and a `.group` section for each.
- **Unwind tables**: `.eh_frame` 79 KB and LSDA 30 KB beside 446 KB of text (joined). Without asynchronous tables the whole compile gains only 0.02 G.
- **Exceptions**: invoke edges, cleanups, landing pads; 28 M for LSDA.
- **Debug info**, above. **Inline assembly**, with constraints, clobbers and `asm goto`, which needs the text assembler.
- **`always_inline`, musttail, coroutines, TLS models, PIC/GOT, stack protector, sanitizer and patchable entries.**
- **ABIs**: SysV, Win64, AAPCS64 with Apple's variant, wasm; `preserve_none`, `ms_abi`; `_BitInt`, `__int128`, x87.
- **Slots that stay in memory** for the debugger and for `setjmp`.

## 2. Units apart and joined: the gap in two factors
Back end, M:

| | `-O0` | `-O1` | `-O2` | `-O3` |
|---|---:|---:|---:|---:|
| 2g apart | 2,457 | 5,968 | 6,165 | 6,424 |
| 2g joined | 1,553 | 5,107 | 5,332 | 5,603 |
| main apart | 2,574 | 8,599 | 8,791 | 9,176 |
| main joined | 1,671 | 7,544 | 7,783 | 8,313 |
| **Repeated over units**, 2g / main | 1.58 / 1.54 | 1.17 / 1.14 | 1.16 / 1.13 | 1.15 / 1.10 |
| **Same work**, joined against FTLC (0.32; 2.19), 2g / main | 4.9 / 5.2 | | 2.4 / 3.6 | |

| main | `-O0` | `-O1` | `-O2` |
|---|---:|---:|---:|
| Functions lowered, apart / joined | 4,184 / 2,435 | 771 / 548 | 771 / 548 |
| VIR instructions lowered, apart / joined | 149,308 / 116,767 | 118,694 / 111,347 | 122,045 / 114,650 |
| Of a name lowered before in another unit | 44 % of fns, 26 % of insns | 32 %, 16 % | 32 %, 16 % |
| **Dropped by the linker** (weak, name seen before, `nm -S`) | 1,713 of 4,188 fns (41 %), 17 % of bytes | 192 of 775 (25 %), 9 % | 192 of 775 (25 %), 9 % |

- "Of a name" also counts unrelated statics of one name: 106 such repeats remain in the joined file at `-O0`.
- Compiling shared bodies once can give at most 0.9 G at `-O0` and 0.8-1.0 G at `-O2`. The front end's repetition is far larger: 15.89 against 1.86 G.

### State that stands in the way of one process with many units
Read in the sources. **Bound to a unit** (hinders sharing of bodies):

| State | Where |
|---|---|
| A symbol in VIR is an index into the unit's `cc::Unit` table, as are strings, signatures and alias tags | `codegen/internal.cppm`, `PrebuiltFunctions` in `include/codegen/gen.h` |
| Functions, costs, labels and debug words kept by symbol number | `PrebuiltFunctions::by_symbol` |
| `once`, `circles`, `unwritten_statics`: facts about the unit that change how a body is optimized | `codegen/internal.cppm:428-434` |
| Options, file table, debug frames and inline trees | `codegen/internal.cppm:415`, `:467-472` |
| Arrays sized by symbol count, allocated each round | `codegen/unit-emit.cpp:641` |
| Error exits by `longjmp` to a buffer of the context | `data-objects.cpp:760`, `build-attempt.cpp:591`, `868`, `914` |

**Per thread, scratch** (no hindrance between functions, but hidden state): VIR's `Context` (`vir/vir.cpp:36`), the allocator's arrays (`register-allocation/state.cpp:72`), loops, alias and about 30 passes with a `thread_local` state. **Global**: the job region pools (`unit-emit.cpp:129`, `514`, `596`), which are shared on purpose.

A way across already exists. Link-time optimization renumbers symbols of a function taken by another unit and refuses units with other options (`codegen/link-exports.cpp`, 524 lines; `doc/PLAN-lto.md` L4).

## 3. -O2
### Stages, Stockfish apart, 2g (samples x 5 M)

| Stage | Plan, G | Measured, G |
|---|---:|---:|
| Front end's lowering | 0.66 | 0.75 |
| Passes before inlining | 0.88 | 0.89 |
| Inlining | 0.55 | 0.53 |
| Passes after it | 2.48 | 2.35 |
| Machine lowering / of it allocation | 0.72 / 0.31 | 0.75 / 0.34 |
| Object | 0.27 | 0.41 |

Passes are 3.24 G, 55 % of the 5.9 G that the profile gives to the back end; counted exactly 3.17 G, 51 % of 6.17.

### What pass runs cost: changing against not changing

| `-O2` | Stockfish 2g | Stockfish main | tramp3d 2g | SQLite 2g | SQLite main |
|---|---:|---:|---:|---:|---:|
| Back end, G | 6.17 | 8.79 | 14.68 | 15.2 | 21.1 |
| VIR insns lowered, k | 120 | 122 | 293 | | 295 |
| Back end per insn lowered, k | 51 | 72 | 50 | | 72 |
| Pass runs, k | 127 | 303 | 291 (see doubts) | 202 | 280 |
| ... that change | 10.4 % | 5.1 % | 11.4 % | 10.7 % | 7.5 % |
| Instructions looked at, M | 16.4 | 25.1 | 40.6 | 44.3 | 52.9 |
| Passes, G | 3.17 | 5.24 | 8.23 | 10.70 | 16.00 |
| **... runs that change, G** | **2.33 (73 %)** | 3.38 (64 %) | 6.18 (75 %) | 8.56 (80 %) | 12.22 (76 %) |
| ... runs that do not, G | 0.84 (27 %) | 1.86 (36 %) | 2.05 (25 %) | 2.14 (20 %) | 3.77 (24 %) |
| `Editor::finish`, inclusive, G | 0.70 | 1.07 | 2.03 | 2.67 | 4.33 |
| `canon_dominated`, with calls outside passes, G | 0.83 | 1.45 | 2.16 | 3.25 | 5.60 |

- The picture holds on C and on another C++ program: about 50,000 instructions per lowered instruction on 2g, 72,000 on main.
- **`simplify` is the largest pass**: runs that change something cost 0.93 G on Stockfish and 2.66 G on SQLite. Mostly rules and value numbering: copying is 20 of its 171 samples on Stockfish.
- Then `promote` (0.31 / 0.80 G), `rotate-loops` (0.24 / 0.52), `thread-branches` (0.10 / 0.83).
- Agent 03's SQLite numbers: of the same kind, another build. Final round, `-fvir-passes=time`: main 13,584 of 197,751 runs change, 2g 18,936 of 184,178. All `simplify` rows: **21 % of pass time on both, CONFIRMED** (Stockfish 18-20 %).
- That option does not count the round before inlining (`build-attempt.cpp:588`): 77,596 of main's 279,684 runs on SQLite.
- Rows that never change anything, final round: main 50 rows, 0.96 G on SQLite; 57 rows, 0.47 G on Stockfish; 2g 42 rows, 0.60 G, and 43 rows, 0.25 G.

## 4. Data structures and seams
- **Instruction**: 16 bytes, `op`, `type`, `flags` and three `uint32_t` that are "a value, an immediate, a table index or an extra offset" (`include/vir/vir.h`). Block 36 bytes, slot 24. A value's number is its place in the array. There are no use lists; `uses_count` counts again.
- **Editing**: `Editor` writes an identity map over all instructions, appends, and `finish` resolves the map and copies the function into the other buffer, renumbered (`vir/edit.cpp`, `vir/vir.cpp:1006`). On Stockfish `-O2` 32,285 editors were made and 14,143 finished.
- **Memory**: reserved once per thread and touched as needed (`vir.cpp:38-80`). The allocator clears about 12 arrays per function.
- **Records**: 16 bytes on x86-64 (`codegen/rec/record.h`); arm64 has its own. Then items, then `as::Context`, partly as text: 878 calls that append text in `codegen` and the x64 and arm64 back ends.
- **Target tests**: 128 `target_is_*` in 22 files of `codegen/`, 5 in `vir/`, none in `vir/pass/`.
- **Front-end types**: 55 files of `codegen` and `arch` name `cc::`; C++ and Rust symbols are written into C's table.
- **`CodegenContext`** has about 90 fields for all targets, debug, exceptions and VIR.
- **Largest functions** (lines): `x64_vir_insn_lower` 3,041, `x64_function_print` 1,437, `a64_vir_insn_lower` 950, `codegen_unit_round_emit` 541.
- **Lines**: `vir` 83,035, `codegen` 29,374, `arch/x64` 40,377 (with assembler and linker), `arch/a64` 24,627, `sema/lower` 37,482, `c/lower` 7,494.
- **Link-time optimization** writes VIR's arrays as they lie in memory, behind a fingerprint of the opcodes (`vir/binary.cpp`, 242 lines). A new layout needs a new writer, but no old files have to be read.

### What #2365 left
- The walker is gone: `src/codegen` +8,082/-31,521 lines, all of `src` +24,180/-42,456. C, C++ and Rust enter through `codegen/gen`.
- For a small source with a struct copy, a loop, a call and a condition, **C and C++ give the same VIR**, text compared after `canon`.
- Written twice still, in `c/lower` and `sema/lower`: calls, statements, built-ins, vectors, atomics, wide integers, inline assembly (by file names, not by diff).
- `-O0` on SQLite against the earlier main: 3.75 to 3.38 G; `-O2` 22.09 to 21.61 G.

## 5. Claims of the proposed plan

| Claim | Verdict | Evidence |
|---|---|---|
| Back end 2.30 / 5.82 / 6.02 / 6.28 G | CONFIRMED within 7 % | 2.46 / 5.97 / 6.17 / 6.42 on the same build; a constant 0.15 G more |
| `-fsyntax-only` 14.04 G | NOT REPRODUCED | 15.89 G; see headers |
| 127 k runs, 16.4 M looked at, 120 k lowered, 136 visits | CONFIRMED | 127,122; 16.41 M; 120,401; 136 |
| About 200 instructions a visit | CONFIRMED | 193; SQLite 241, tramp3d 203 |
| 29 k runs, 1.1 M, 2.3 k `finish` at `-O0`; 120 k, 15.1 M at `-O1` | CONFIRMED | 29,204; 1.14 M; 2,261; 119,598; 15.06 M |
| One run in nine ends in an edit | CONFIRMED | 13,259 of 127,122 change (10.4 %). About 850 of those without `finish`, `rename` or `canon`, mostly `join-blocks`; `rename` adds 2,750 edits. The count misses little |
| "It is the number of visits that costs" | **WRONG as a cause** | No-change runs are 90 % of runs but 27 % of pass cost |
| Passes are 56 % | CONFIRMED | 51-55 % |
| The stage table | CONFIRMED | Section 3; object is 0.41, not 0.27 |
| `-O1` runs 94 % of `-O2`'s passes | CONFIRMED | 94 %; 97 % of the cost |
| The profile is flat | CONFIRMED | 2g `-O2`: top function 7-12 %, top 10 about 30 % |
| Editing in place saves at most 0.37 G | **NOT A CEILING** | `finish` is 0.70 G gross, `canon_dominated` 0.83. 0.37 could be a net figure for today's representation; its derivation is not given |
| `-O0` costs more than all of FTLC | PARTLY | Apart 2.46 against 2.19 G; joined 1.55 |
| 164 rows | PARTLY | 163 on 2g, 170 on main |
| 16 places call `slots_escaping`, each reading the whole function | CONFIRMED | 17 calls in 16 files; returns at once without slots. 19,240 calls, 0.07 G |
| `promote`: 5 rows, 2,500 lines | CONFIRMED | 5 rows, 2,536 lines |
| 7 files ask whether a load sees a store | CONFIRMED, low | At least 11 files |
| 4 trip count finders | CONFIRMED, low | `unroll`, `unroll-branches`, `loop-rounds.h`, `search-loops`, `fill-loops`, `count-down`, `vectorize` |
| 5 private structs for an access | CONFIRMED | `loop-bases`, `unread-stores`, `slp-internal.h`, `vectorize`, `slot-promotion/copies`; others under other names |
| `FunctionBuilder` is one entrance for three languages | CONFIRMED | #2365 |
| Trial gate: 1.3 G at `-O1` | **DOUBTFUL** | Below |

**The gate.** At `-O1`, 2g: passes 3.01 G (changing runs 2.22, no-change 0.79) and inlining 0.46, together 3.47 G. Take away every no-change run and all of `finish` (0.67) and 2.0 G are left, for use lists that cost nothing. The other 0.7 G must come from fewer or cheaper edits. Joining units gives perhaps 14 % of it. FTLC's whole optimizer, which the plan gives as 1.63 G, misses the gate too. The plan's stop line, 2 G, is where perfect mechanics alone would land.

**Use lists and a work list.** INFERRED: about 10 instructions to link or unlink an operand and 1.6 operands per instruction. For the 0.3 M instructions built or inlined plus the edits that is well under 0.05 G on Stockfish. So use lists are cheap against `finish`. What they do not remove is the rules' own work, the largest part. Memory would grow by 8-12 bytes per operand. FTLC and its speed do without kept use lists (findings 01, section 3).

## 6. Repair or rewrite
Settled already by measurement (RECORDED, not repeated here):
- Caching the loop forest: not worth it, all loop finding is 0.7 % of SQLite `-O2` (`doc/PLAN-codegen-architecture.md`).
- `canon` from the first changed block only: at most 5-6 % of a unit (`doc/PLAN-vir-incremental-canon.md`).
- Skipping loop, float and slot rows on functions without them: -0.95 % on SQLite, -0.03 % on a C++ file (`doc/PLAN-vir-passes.md`, P10). **This speaks against the plan's "passes run when there is something for them" as a main saving.**
- Optimizing functions with a single call only in the caller: slower, 4.02 to 4.85 s (`prior/EXPERIMENT-fast-sema.md`).

| Cost | Stockfish `-O2`, 2g | SQLite `-O2`, 2g | Ceiling from removing it |
|---|---:|---:|---|
| `finish` | 0.70 G | 2.67 G | 11 % / 18 % of the back end, gross |
| Runs that change nothing | 0.84 | 2.14 | 14 % / 14 % |
| Work repeated over units | 0.83 | about 0 | 14 % / 0 |
| `slots_escaping` | 0.07 | 0.17 | 1 % |
| CFG and dominators (overlap with the others) | 0.33 | 0.93 | 5 % / 6 % |

**For repair**: 2g against main is 8.79 to 6.17 G and 21.6 to 15.7 G with today's representation. No row of this table is larger than that. INFERRED: part of it may be work that main does and 2g does not; the two outputs were not compared for speed here.
**For a rewrite**: the levels' floor. INFERRED: with the first three rows gone Stockfish `-O2` stays near 3.8 G, and `-O0` near 1.2 G with everything skippable gone. FTLC's 0.32 G needs fewer representations, not faster ones.

## What this implies
1. `-O0` first is a fair test of the architecture: its cost is per instruction and spread over nine stages (section 1).
2. An `-O0` budget has to include lowering in the front end: 0.44 G is above FTLC's total.
3. About 0.5 G (joined) and 0.8 G (SQLite) of `-O0` can go without a new design. The new path should be compared with that, not with today.
4. Budget `-O0 -g` too: it costs 1.2-2.5 G more, largely text.
5. Instructions and CFI as text cost more on AVX2 code than all record encoding.
6. At `-O2` the target is the cost of a changing run, above all `simplify`, more than the number of runs.
7. The trial's 1.3 G is not reached by mechanics alone; decide beforehand what work is dropped.
8. Sharing bodies over units matters for the back end at `-O0` (1.6x), little at `-O2` (1.16x); symbols by unit index are the main obstacle, and link-time optimization has the renumbering.
9. 2g's repairs are the baseline to beat: measure against them, not against main.

## Gaps and doubts
- Samples: a stage below 2 % is uncertain by about a fifth. SQLite's `-O0` profile lost about 10 %. In main's C lowering, tree walk and builder were not told apart.
- "Changes" is the pass's own answer. A run that changes also looks, so its cost is not all editing.
- tramp3d's count of runs on 2g comes from the rebased 2g build; its totals from 2410c1f28f. SQLite's lowered instructions on 2g at `-O2` were not recorded.
- The gdb job for SQLite on the rebased build failed (`stdarg.h` not found) and was replaced by 2410c1f28f.
- Skippable and structural are judgements from reading. Only the three optional rows were switched off and measured; whether tests and the debugger bear it was not tried.
- Not measured: arm64, wasm and Windows; several threads; the cost of use lists in practice; VIR of C and C++ on more than one small source.
