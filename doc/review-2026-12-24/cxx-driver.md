# Track CXX-FIXES-AND-DRIVER: review of 2026-12-24

Read-only review. Paths are relative to the review worktree (origin/main c08a8e4ac0); line numbers are of
that tree. Nothing was built or run. "old analysis" = `sema/` with its two lowerings `emit/` (C AST) and
`vir-build/` (direct VIR) and the mangler `abi/itanium/mangling/`; "sema2" = `sema2/` with `sema2/lower/`
(its own mangler, linkage, visibility, static storage).

## How the two analyses are chosen and what they share (asked for)

- One owner in the compiler: `src/driver/job.cpp:146 uses_sema2()`. sema2 when the edition is C++20 or
  later and none of: `-g`, a Windows or Apple target, `-fcxx-prefix=`, `-fcxx-dump=`; the last
  `-fsema2`/`-fno-sema2` wins. The answer travels as `CplusplusCompileOptions::sema2`
  (`include/frontend/cplusplus/compile.h`) to `frontend/cplusplus/driver/compile.cpp:853` and to the
  preprocessor's `__has_*` answers (`cplusplus_feature_checks`).
- Shared: lexer, preprocessor, parser (which branches on `behavior.sema2` at 14 places), pragma
  directives and `TokenStream` (pragma positions), `SymbolPragma`/`WaitingSymbolPragmas` in
  `cplusplus.h`, `ext/gnu/register-names.cpp`, the C AST builder / back end, `X86Operator`.
- Not shared, so every fix there is written twice or reaches one side only: mangler, symbol linkage,
  visibility, guard variables, vector lowering, x86 builtin lowering, constant evaluation, layout.

### Fixes of the day by which analysis they reached

| Fix | old analysis | sema2 | note |
|---|---|---|---|
| `#pragma weak` / `redefine_extname` / `GCC visibility` (4e94543289, 1c977178da) | yes | yes | written twice, CX4 |
| guard variable has its variable's visibility (1c977178da) | yes (3 call sites in emit/static-storage.cpp) | yes (one `guard_variable`) | ok |
| ABI tags of an inline namespace (76e0af9ad0), parameters without derived tags (dfa3a5858c) | yes | yes (same day, both manglers) | 76e0af's mangler code was rewritten later the same day |
| `aligned` on a typedef-name of an array (f49fa22b4a) | yes | yes | same rule edited in both |
| x86 builtin evaluates the arguments its instruction drops (5b08383495) | yes (vir-build) | yes | plus the C walker: three lowerings, one shared predicate `X86Operator::drops` |
| always_inline/noinline of constructors (26c143ebd1) | yes | yes (defaulted ones) | ok |
| vector condition `m ? a : b` (ea7c8971ab, a62f831a2d) | yes | sema2 had the select; the mask shortcut was added to it too the same day (b33be28097, other track) | `lanes_are_masks` twice, CX3 |
| default constructor that is a template (1f440b4596, 9740c6eec3, ffe3fa7a6f) | yes | partly (9740c6eec3 touched special-members) | gaps of both listed in TODO.md:1787-1803 (KNOWN) |
| linkage of member templates, local types, specializations, closures (dfa3a5858c, 07f62139dc, 000ca1041d) | yes | no change | tests pass under sema2 (programs.tsv "compiles", cxx-abi default C++20), so sema2 did not have these |
| closure name in a member's initializer (128d17a8c9) | yes | no change | its test (cxx/mangle) runs sema2 by default now: see CX7 |
| static locals of only-inlined functions (b9f6f1b81c, a9507c5f35), 16-byte local arrays (edab3d0d8b), explicit instantiation of member classes (2f9c4edf78, 04c5ebef94), cast to reference to const (82b7d3d649), `&x != &x` (be767e56eb), class template named as variable (996ef40797) | yes | no change | old-only bugs by the commit messages ("which the C front end and sema2 have"); their tests run sema2 on Linux now (CX7) |
| `-fno-aligned-new` (6353bbf313) | **no** | yes | CX21: silent in the old analysis |
| arm64 clz/cls builtins (a1f455d1f4), cast alignment (5b08383495), explicit object parameter position (cd2f5abd2e), static structured bindings (04fcfb9464) | no | yes | sema2-only by intent; old analysis not checked by me |

## Findings

### 1. DUPLICATION

**CX1 (medium) The driver knows what an option takes in four hand-kept lists** — c3c1432c0d, 7d5aaf3524,
b186b9d21a. `src/driver/cmdline.cpp` `option_defs` (the table), `src/driver/link-request.cpp:13
link_option_takes_value` (33 names), `:57 option_takes_value` (85 more "ignored" clang options, added by
7d5aaf3524), `:171 stops_before_link`, plus `src/driver/link-linux.cpp:253-275` and link-mingw's own
compare chains, `cmdline.cpp:1642 is_cxx_argument`, and re-scans of the raw words in
`driver/predef.cpp:255` and `frontend/cplusplus/driver/compile.cpp` (28 `strcmp(a, "-...")`; 171 across
the driver). job.cpp says it itself: "only the parser knows what every option takes", then guesses before
the parse (`several_inputs_possible`). Harm, seen the same day: 7d5aaf3524's new list made
`v++ -T x.ld -O2 a.c` lose `-O2` or `-c`, fixed an hour later by b186b9d21a with one more special case in
both link steps. Any clang option with a separate value that is on no list has its value taken for an
input once `-x` is given (a second job, "no such file"). Smallest fix: give `option_defs` rows for the
ignored options (an `ArgKind::Separate` row with no handler) and have link-request.cpp read arity and
"stops before link" from the table. CONFIRMED by reading.

**CX2 (medium) The target triple is interpreted in five places with their own alias lists** —
c3c1432c0d, 7d5aaf3524, 76e0af9ad0. `cmdline.cpp:722 handle_target` (`strstr(triple, "x86_64")`,
"mingw32|windows|win32", "darwin|apple"), `cmdline.cpp:698 target_has_code` (new; exact architecture
component, its own x64/arm64/"others" arrays), `link-linux.cpp:36`, `link-mingw.cpp:36`,
`frontend/pp/target-query.cpp` (new; `architecture_spellings`, `system_spellings`), and
`link-request.cpp:190` finds `--target` by its own scan. Two of them were added that day, and 7d5aaf3524
already had to teach `handle_target` what `target_has_code` knew (amd64 without a dash). Harm: the pieces
can disagree on one triple (code generated for the "nearest" target while `__is_target_arch` and
`target_without_code` answer for the written one). Fix: parse the triple once in the driver into
{architecture, vendor, system, environment} and hand that to pp::Opts and the link steps. CONFIRMED.

**CX3 (medium) `lanes_are_masks` was written twice on the same day and already differs** — a62f831a2d
(`frontend/cplusplus/vir-build/vectors.cpp:903`) and b33be28097 (`sema2/lower/vectors.cpp:1041`, other
track). Both decide from the expression's shape that every lane is 0 or -1; the old one accepts `!v`,
sema2's does not. The fact is VIR's to know (a lane compare's result is a mask; `vir/known-bits.cpp`,
the simplifier), where the C front end would get it too; a front-end shape test also misses a mask held
in a variable. Fix: one simplify rule "compare-not-zero of a lane mask is the mask", delete both.
CONFIRMED.

**CX4 (low-medium) The weak / redefine_extname / visibility-pragma rules are new in both analyses** —
4e94543289, 1c977178da. `sema/ext/gnu/symbol-pragmas.cpp` (126 lines) and
`sema2/rules/declaration/symbol-pragmas.cpp` (124): the same [impl.clang] decision (which declaration a
pragma applies to, defined before, C linkage, overloaded, waiting list) in two spellings; the pragma
visibility rule likewise (`emit/symbol-visibility.cpp own_visibility`, at emit time, against
`sema2/context/function.cpp add_pragma_visibility`, at declaration). The review commit 1c977178da had to
edit both files for each point. The shared part stops at the records (`cplusplus.h:977-1032`). Fix: one
function over the five facts both sides have (count found, function-or-variable, defined, C linkage,
internal) returning apply/wait/report. CONFIRMED.

**CX5 (low) vtest re-derives the driver's choice of analysis** — 6fd641f4dc, b220a1db3c.
`src/bin/vtest/suite-cxx-run.cpp:173 flags_use_sema2` copies `uses_sema2` with other inputs: the host's
OS instead of the target, `-g` only as that exact word, no `-fcxx-prefix=`/`-fcxx-dump=`; the edition
test `>= 20 && < 98` is also repeated in `compile.cpp:642`. The harness uses the guess to drop xfail
marks. Fix: tests pass `-fsema2`/`-fno-sema2` explicitly, or the driver prints its choice. CONFIRMED.

**CX6 (low) Small repeats**: the x86-64 "local array of 16 bytes is 16-aligned" rule now in three places
(`vir-build/declarations.cpp:225`, `sema2/context/class-layout.cpp:668`, `codegen/prepass.cpp:32`;
edab3d0d8b, 04c5ebef94); "has constructors" still asked as `first_constructor || constructor_templates`
in `sema/expression/new-expression.cpp` (1f440b4596) although 9740c6eec3 added `has_constructors()`.

### 2. ARCHITECTURE (tests and harness included)

**CX7 (high) Since 6fd641f4dc the Linux CI no longer runs the old analysis's code generation, while it
stays the production path and kept receiving fixes.** `vtest cxx-run` (3,989 programs), `cxx-abi` and
`cxx-mangle-unit` compile with `-std=c++20` by default (`suite-cxx-run.cpp:60`,
`suite-cxx-mangle-unit.cpp:73`), so on Linux they go to sema2; no test file has `-fno-sema2` (0 of 3,989;
one has `-std=c++11`), and no CI row passes it (`src/ci-tests.cmake:45,47,73,129,137`; only cxx-prefix and
cxx-unsupported ask for the old one). The old analysis still compiles every C++17-and-older unit, every
`-g` build, Windows, Apple and every `-fcxx-prefix=` (vbuild) compile. Consequences:
- the regression tests that came with about twenty fixes to `sema/`, `emit/`, `vir-build/` and the old
  mangler that day (b9f6f1b81c, a9507c5f35, edab3d0d8b, 2f9c4edf78, 04c5ebef94, 82b7d3d649, be767e56eb,
  1f440b4596, 9740c6eec3, ea7c8971ab, a62f831a2d, dfa3a5858c, 07f62139dc, 000ca1041d, 128d17a8c9,
  26c143ebd1, 1c977178da's guards) execute sema2 on Linux: reverting the fix would not fail them there;
- ccb4ffdf75 deleted the old analysis's own `-O0` symbol lists and the `cxx-run-symbols-differ` marks, and
  `suite-cxx-run.cpp:272` drops every xfail when sema2 is in use, so the old path's known differences are
  recorded nowhere;
- what is left for it on Linux: `-g` suites, cxx-prefix (object equality at -O1), claims/dumps (no code),
  cxx-apple (compile only), the macOS job (not required) and whatever packages build as C++17.
Partly KNOWN: doc/PLAN-sema2-migration.md "Switching" records the decision and that sema1's later fixes
must be looked for in sema2, not the lost coverage. Smallest fix: one CI row
`vtest cxx-run -O 0 --vflags -fno-sema2` (and cxx-abi, cxx-mangle-unit) until `sema/` is removed.
CONFIRMED by reading the suites and CI table; not determinable by reading: which analysis each test ran
under when its commit was verified.

**CX8 (medium, KNOWN/decided) `-g` selects another front end** (`job.cpp:149`, `:493
old_for_debug_info`). A project's debug and release objects come from two analyses with different
accepted language, refusals and symbols; the repo's own rule for C is ".text unchanged under -g". Recorded
as a decision of 2026-12-24 in PLAN-sema2-migration.md; 6353bbf313 adds a closing note when the old one
refuses. Listed because it multiplies CX7.

**CX9 (medium) The parser decides which GNU attributes analysis sees from clang's per-target capability
table** — e56d08cea5, then three exception patches the same day: dllimport/dllexport (43d080fee1), noipa
(514edd4e06), musttail/preserve_most (afdf5002f6). `parser/declaration/attribute-specifier.cpp:181-190
gnu_attribute_analysed`. An attribute that has a rule in an analysis but no row for the target is passed
over without a word: the day's instances were noipa functions inlined, musttail calls made ordinary
(stack overflow on arm64) and a bogus redefinition error. The list of names with a rule belongs to the
analyses (`gnu_attribute_has_rule` existed for one commit and was replaced by a literal "noipa"). Fix:
ask the rule tables, or keep every attribute in the tree and let analysis ignore. CONFIRMED.

**CX10 (medium) Symbol linkage of the old analysis still has two owners** — dfa3a5858c, 07f62139dc,
000ca1041d. sema sets `Entity::linkage_of_name` at six places that call
`type_without_external_linkage(t, visible, arguments)` with three different flag combinations
(`sema/basic/translation-unit.cpp:578,588`, `class/friend.cpp:1127`, `instantiation.cpp:2513,2611`,
`declaration/placeholder-type-specifier.cpp:864`), and `emit/symbol-linkage.cpp:44-125` then overrides to
Local by four more rules; the friend rule at `:106-109` recomputes with `(true, true)` what friend.cpp
decided with `(true)`. 07f62139dc removed one such late correction (`specialization_visible`) under the
title "decided at its declaration"; the three commits each flipped one flag at one call site, each found
by the next review. Harm: weak-versus-local mistakes (two units sharing one function and its statics) are
silent and each needs a two-unit test. Fix: compute the symbol's storage once where the entity is
declared (one function taking the entity, not a type and two booleans); `symbol_linkage_of` only reads.
CONFIRMED.

**CX11 (medium) Checks loosened so that both analyses pass** — 6fd641f4dc: five asm-shape tests.
`src/test/asm-shape/x64-o0-this-once.cpp` now has `TEXT: movq (%r(ax|di)), %r` (any one load through
this) and keeps `NO-TEXT: movq -8(%rbp), %rcx`, the old analysis's slot and register: under sema2 a
reload of `this` for each access (the Stockfish regression the test exists for) passes.
`x64-o0-vector-literal.cpp` accepts either of two instructions. e6f13b0b34: cxx-target accepts any
error that cites `expr.reinterpret.cast` (`suite-cxx-target.cpp:201,211`). Fix: one test per analysis
with exact text (`-fsema2` / `-fno-sema2` in the flags). CONFIRMED by reading the patterns.

**CX12 (low) Exceptions by name or platform in harnesses**: `suite-cxx-libcxx-apps.cpp:105` skips the
whole `-fsema2` check on arm64 because one program (chrono, SVE in glibc's math.h) is refused there
(e097bace08); `suite-vir-equiv.cpp opaque_row` gains `lane-moves-joined` (65d283b8a1), a pass excused
from the equivalence check by name; `suite-cxx-run.cpp:272-274` drops all xfail marks by the harness's
guess of the analysis, leaving 16 stale `cxx-run-xfail` marks in the tests. No new known-failure file
and no new Python or shell harness in this track (a1f455d1f4 removes a known line;
`xfail-aarch64.tsv` is from 2026-12-14).

**CX13 (low) The parser builds different trees for the two analyses**: `behavior.sema2` is read at 14
places in `parser/` (two added that day: `parameter-declaration-clause.cpp:168`,
`attribute-specifier.cpp:92 at_named_lock`). Migration state; each one is a place where a parser fix
reaches one analysis.

**CX14 (low) New driver messages do not go through one path**: 33 raw
`dprintf("vcc: error|warning ...")` in `src/driver` (7 added that day: unsupported target, `-o` with
several outputs, `-x` after the last input, unknown language, unused assembler input) and
`fprintf(stderr, ...)` in `bin/v++/v++.cpp:447`; none is a diagnostic record (no `-Werror`, `-w`, JSON or
SARIF, no id). Unknown options are still ignored without a message unless on the reject list.

**CX15 (low) Two mechanisms for "this code reads the FP environment" in the C front end** — 76e0af9ad0
and 05846bf84f. `#pragma STDC FENV_ACCESS` is scoped per block and stored per function body
(`frontend/c/pragma.cpp:176-203`, `AstBodyFlagFenvAccess`); Microsoft's and clang's pragmas set the
unit-wide sticky `c->floating_environment` (`pragma.cpp:262-264`, read in
`codegen/vir/pipeline.cpp:138`), which no `off` takes back. `pragma_reads_environment`'s
`STDCFENV_ACCESSON` case is unreachable (STDC returns at `pragma.cpp:215-218`). Conservative, not wrong.

**CX16 (low) `vector_select_kind = 27`** (`include/frontend/cplusplus/sema.h:276`, ea7c8971ab): a
conditional encoded as a VectorShuffle node with a builtin number that must stay clear of
`vector_builtin_kind`'s; every reader of that node kind has to know it. Also
`virbuild_value_unwritten` (1c977178da): eight call sites in the two lowerings must each remember to say
that a value lives in the flags only, or `-g` shows a register nothing wrote (SUSPECTED incomplete; a
test that prints every condition under gdb would settle it).

### 3. OWNERSHIP

**CX17 (low) `cplusplus::process_ends_after_job`** (`include/frontend/cplusplus/owned.h:896`, an inline
global) is written by the driver's `job_run_inputs` (`driver/job.cpp:879`) with an unsynchronized
test-then-write; safe only because `v++`'s main is the one place that sets it. It should be a field of
the job's environment. CONFIRMED.

**CX18 (low) Analysis facts stored in the token stream**: `TokenStream::attributed_namespace`
(`parser/token-stream.cpp:73`, 4e94543289) lets either analysis append to parser-owned state that
`share_from` clones for prefixes (`:538`); the answer of `visibility_pragma_at` then depends on which
namespaces analysis has registered so far.

Nothing else found: the track adds no environment read and no new global or thread-local (grep over the
51 diffs); `cc::tables_init` now runs once per process whichever front end is first (76e0af9ad0), which
fixes a real cross-job race in vccd; the header-cache signature gained the triple with the new target
queries (`pp/header-cache-key.cpp:101`), so the cache does not leak answers between targets.

### 4. PERF

**CX19 (low) `TokenStream::symbol_pragmas_before` counts from zero on every declaration**
(`parser/token-stream.cpp:78-85`), and the old analysis calls it for every declaration while any pragma
waits (`sema/semantic-analysis.cpp:706-708`): pragmas x declarations. 1c977178da measured 9 % left at
500 x 20,000. Fix: start at `symbol_pragmas_read`. CONFIRMED.

**CX20 (low, SUSPECTED) `visibility_pragma_at` scans every attributed namespace** inside a pragma region
(`token-stream.cpp:67`): libstdc++ reopens `namespace std __attribute__((visibility("default")))` in
every header (thousands of entries a unit), and the old analysis asks per declaration of each entity at
emit time without a cache (`emit/symbol-visibility.cpp pragma_visibility`). Settle with instructions on
a libstdc++ unit whose own code sits in a `#pragma GCC visibility push`.

Several-input command lines parse the options once more per input plus a pre-scan (`job_run_several`):
negligible.

### 5. MEMORY

**CX21m (low)** `attributed_namespaces` grows by one entry per namespace-definition with a visibility
attribute, never merged, and is cloned per prefix user; `EntityDeclaration::after_definition` and
`EntityDetails::alignment_of_typedef` add a flag each to per-declaration / per-entity records
(4e94543289, 04c5ebef94). Sizes not measurable by reading; SUSPECTED small.

### CORRECTNESS (tripped over)

**CX21 (medium) `-fno-aligned-new` is honoured by sema2 only** — 6353bbf313. `driver/predef.cpp:255-263`
undefines `__cpp_aligned_new` for every C++ job and `compile.cpp:821` sets `behavior.aligned_new`, which
only `sema2/rules/basic/allocation-functions.cpp:470` reads (`cplusplus.h:165` says so). With
`-std=c++17`, `-g`, Windows or Apple the old analysis still calls `operator new(size_t, align_val_t)`
for an over-aligned type, without a message: the macro says no and the code says yes. C++17 projects are
exactly the ones that pass this flag. Fix: read it in the old `new_expression`, or refuse the option
there. CONFIRMED by grep (no reader in `sema/`).

**CX22 (low) `-fsema2 -std=c++17` is analysed by C++20's rules**: 6fd641f4dc removed the error; a note
appears only when there are errors (`compile.cpp:641-643`). Code whose meaning changed between the
editions compiles silently as C++20. Developer option.

**CX23 (low) TODO.md:497-500** still lists the old analysis's vector-condition bug that ea7c8971ab fixed.

## The bug batches, per bug: cause or symptom

| Commit | Bug | Verdict |
|---|---|---|
| 76e0af9ad0 | `__is_target_*` | at the cause (answered from the triple, table rows deleted, cache key extended); adds a 5th triple reader (CX2) |
| | STDC FP_CONTRACT / FENV_ACCESS | at the cause, scoped state saved with lazy bodies and replay; second mechanism beside it (CX15) |
| | type defined within itself, 2^61 arrays | at the cause (not read in full) |
| | tables set up twice | at the cause (one Once) |
| | ABI tag of inline namespace | at the cause, both manglers; code replaced later that day |
| | long operator chains | sema2 part not read in full |
| 4e94543289 | #embed, #if | not read |
| | x86 assembler, vlink ifunc | not read |
| | visibility / weak / extname pragmas | at the cause, but twice (CX4), with state in TokenStream (CX18) |
| | defaulted comparison instantiation | at the cause (`DefinitionApart`, a restore of two context fields) |
| | -O2 -g rewritten value | not read (VIR) |
| 05846bf84f | strict FP exceptions | options at the cause in the table (three handlers); pragmas by a whitespace-stripped substring test (CX15) |
| | always_inline across target features | at the cause, one new `UnitServices::may_inline` |
| | condition-merge relay | one-line guard; VIR track |
| 1c977178da | guard visibility | at the cause, both analyses |
| | extname scopes, pragma lookup cost | at the cause (`WaitingSymbolPragmas` marks by name) |
| | -g condition in flags | symptom-shaped: a note at each of eight sites (CX16) |
| | assembler, ifunc, #embed, #if | not read |

No bug batch added a user option beyond clang's own (`-ffp-exception-behavior=`, `-ffp-model=`,
`-fno-aligned-new`, `-f[no-]sema2`), an environment variable or a global.

## packages/

a0af6f9668 (PostgreSQL 18.6) and 27296f3b86 (Skia): no patch to either project. PostgreSQL: its own
configure and make, `--enable-cassert`, `--without-icu --without-readline`, TAP tests off. Skia: GN with
PDF, SVG, Skottie, ICU, HarfBuzz and GPU back ends off (dependencies, not compiler gaps),
`-DGPU_TEST_UTILS=1` so that dm links in an official build, and `ar="ar"` (the system's archiver, not
`var`). Nothing there hides a compiler gap that I could see.

## Commit log

| Commit | Verdict |
|---|---|
| 2055a96282 vir: lane of a splat | not read (VIR; 452 lines) |
| a0af6f9668 packages: PostgreSQL | read in full; ok |
| 2157998489 vtest: cxx-sema --by-std | read in full; ok |
| afdf5002f6 cxx: what CI found | only skimmed (parser/attribute part read: CX9; sema2 parts not) |
| 27296f3b86 packages: Skia | read in full; ok |
| 5b08383495 Skia speed: CI and review | only skimmed (front-end parts read; vtest, interpreter, condition-merge not) |
| 9e6c0a7b7e doc | not read |
| c3c1432c0d driver: command lines | read in full; CX1, CX2, CX14, CX17 |
| 7d5aaf3524 driver: review | read in full; CX1, CX2 |
| b186b9d21a driver: linker script | read in full; CX1 |
| 06c49a22cd cxx-libcxx-apps with -fsema2 | read in full; ok (a stricter check) |
| e097bace08 cxx-libcxx-apps x86-64 only | read in full; CX12 |
| 76e0af9ad0 seven bugs | only skimmed (mangler, C pragmas, codegen, pp key read; sema2 chains, declarator, target-query body not); CX2, CX15 |
| e6f13b0b34 cxx-target by clause | read in full; CX11 |
| 4e94543289 five bugs | only skimmed (all C++ parts read; pp, assembler, linker, VIR parts not); CX4, CX18, CX19, CX20 |
| 05846bf84f strict FP | read in full (code); CX15 |
| 1c977178da review of 1596 | only skimmed (C++, vtest, -g parts read; assembler, linker, pp not); CX4, CX16 |
| 6fd641f4dc default C++20, sema2 | read in full; CX5, CX7, CX8, CX11, CX22 |
| 57831d27a5 #embed token | read in full; ok |
| ccb4ffdf75 cxx-run symbol lists | code read, lists skimmed; CX7 |
| 65d283b8a1 tests: 64-bit integers | only skimmed; CX12 |
| a1f455d1f4 sema2: clz/cls | only skimmed; ok |
| 6353bbf313 refusals, -fno-aligned-new | only skimmed (driver, compile.cpp, diag read; inventory, allocation-functions not); CX21, CX1 |
| b220a1db3c cxx-run names the analysis | only skimmed; CX5 |
| b9f6f1b81c static locals, only inlined | read in full; its refusal was replaced by a9507c5f35 |
| 43d080fee1 dllimport/dllexport | read in full; CX9 |
| e56d08cea5 sema2: coroutine wrappers | only skimmed (parser, ext/, token-stream read; sema2 rules not); CX9, CX13 |
| 996ef40797 class template named as variable | read in full; ok |
| 514edd4e06 noipa | only skimmed; CX9 |
| 2f9c4edf78 explicit instantiation | read in full; reworked by 04c5ebef94 |
| a9507c5f35 static locals keep values | read in full; ok, CX7 for its test |
| edab3d0d8b 16-byte arrays | read in full; CX6 |
| 82b7d3d649 cast to reference to const | read in full; ok |
| 1f9c67b48a typedef-name with its class | read in full; ok |
| 04c5ebef94 review of instantiation, alignment | read in full; ok |
| be767e56eb two pointers equal | read in full; ok (linear scan of evaluation objects existed before) |
| 43a9c0ea3d doc | not read |
| f49fa22b4a aligned typedef of array | read in full; ok (both analyses) |
| 1f440b4596 new T, constructor template | read in full; CX6 |
| 9740c6eec3 element default constructor template | only skimmed; ok |
| ffe3fa7a6f explicit constructors stay | only skimmed; ok (takes back part of 9740c6eec3, logged in TODO.md) |
| ea7c8971ab vector condition | read in full; CX16, CX23 |
| a62f831a2d vector condition comparison | read in full; CX3 |
| dfa3a5858c linkage of member templates | read in full; CX10 |
| 07f62139dc linkage at declaration | read in full; CX10 |
| 000ca1041d closures of partial specializations | read in full; CX10 |
| cd2f5abd2e explicit object parameter | read in full; CX13 |
| 26c143ebd1 always_inline constructors | only skimmed (sema2 tail not); ok |
| 128d17a8c9 closure in member initializer | read in full; ok, CX7 for its test |
| 04fcfb9464 static bindings, friends' declarators | only skimmed (parser part read); ok |
| 1e31b3de00 comment citation | only skimmed; ok |

Counts: 29 read in full, 18 only skimmed, 4 not read (of 51; no virprove commit was in the list).
