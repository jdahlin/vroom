# Review: the C++ front end and code generation

Reviewed 2026-12-06 at commit `8812728ac`.  File and line numbers are that
commit's.  By the end of the same day main had moved 145 commits (34,076
lines added, 21,327 removed); the sites in section 3 were looked up again at
`b0494387c` and are still there, nothing else was rechecked.

Scope: `src/frontend/cplusplus/` with `src/include/frontend/cplusplus/`,
`src/codegen/`, `src/vir/`, `src/arch/a64/` and `src/arch/x64/`.  Not
reviewed: the C front end, the preprocessor, the assemblers, the linkers,
vccd, the harnesses.  Three crashes in the C front end turned up on the way
and are in section 3.

Method: reading the source, counts by grep and small scripts, and two
delegated read-throughs, one per area.  Each finding carries how far it was
taken:

- **run**: a small input shows it, against clang where a reference is needed;
- **read**: confirmed in the source by the reviewer, not run;
- **reported**: from a delegated read-through, not checked again;
- **suspected**: plausible from reading, not confirmed.

The plans and status files in `doc/` were not used as evidence.  The
proposals that follow from this review are in `PLAN-robustness.md`.

## 1. Summary

The C++ front end and the VIR back ends work end to end and are verified
against clang more thoroughly than most young compilers.  Their best
property is that they refuse instead of guessing: a declaration the analysis
has no rule for is recorded with its subclause and the line of vcc that
refused it, the lowering keeps the first failure, and code is generated only
when every declaration was well-formed and the whole unit was lowered.

Three weaknesses matter more than the rest:

1. **Release builds check nothing about themselves.**  The tree has no
   `assert` and 15 `VBUG` call sites in 445,000 lines.  The C++ front end's
   bounds, `optional` and `Analysed` checks are written but compiled only
   into the ASan build.  The VIR verifier and the allocation checker run
   only when asked for.  An internal inconsistency is therefore undefined
   behaviour in the compiler: a crash at best, wrong code at worst.
2. **Optimizations sit where they cannot be tested alone.**  Every
   optimization runs on the builder's pre-IR, which has no text form; VIR,
   which has a parser, a printer and a verifier, has one registered pass
   that the compiler does not use.  Eight separate mechanisms forward
   stores to loads or delete stores, each with its own alias reasoning
   (section 4.2).
3. **Structure only ever grows.**  Half of all function-body lines are in
   functions longer than 100 lines, the analysis is one class of 7,948
   lines with about 200 boolean mode members, and a fix arrives as one more
   case with the project that needed it named in the comment.

The review found one silent miscompile (arm64, `setjmp`), one crash in the
C++ front end, four wrong answers of the front end, and two memory-safety
defects in the middle end by reading.  Section 3 lists them.

## 2. State as built

### 2.1 Size

| Part | Lines (`.cpp`, `.h`, `.inc`) | Functions over 250 lines |
|---|---:|---:|
| `src/` without tests | 445,047 (`.cpp`, `.h`) | 170 |
| `frontend/cplusplus/` | 183,395 | |
| - `sema/` | 119,764 | 63 |
| - `parser/` | 18,487 | 2 |
| - `lower/` | 14,434 | 5 |
| `include/frontend/cplusplus/sema.h` | 10,418 | |
| `codegen/` (`vir/` 24,929, `walk/` 10,643) | 49,703 | 16 |
| `vir/` | 12,899 | 9 |
| `arch/a64/` (`codegen`, `vir`, `as`) | 20,400 | 10 |
| `arch/x64/` (`codegen`, `vir`, `as`) | 22,719 | 8 |
| WebAssembly (`arch/wasm/`, `platform/wasm/`, `ld/wasmld.cpp`; disabled) | 13,105 | |

History: 7,621 commits in 29 days (2026-11-07 to 2026-12-05); 3,519 touch
`frontend/cplusplus/` (begun 2026-11-16), 784 touch `codegen/`, `vir/` or
`arch/`.  The busiest day put 469 commits into the C++ front end.

### 2.2 The C++ front end

- Its own lexer and preprocessor (`lexer/`, `preprocessor/`, about 15,000
  lines) beside the C front end's (`frontend/pp/`, `frontend/lex/`).  Both
  have to stay clang-exact.
- The parser builds an untyped syntax tree; 370 typed views over it are
  generated (`syntax-views.inc`, 20,015 lines).  The parser never includes
  the analysis; it classifies names with its own table and keeps what it
  cannot parse as tokens.
- `semantic_analysis` builds hash-consed types, entities and a flat tree of
  semantic nodes.  Handles are typed 32-bit indexes.  Types and entities
  live in `stable_array` (a 4 GiB reservation that never moves); semantic
  nodes live in a reallocated `owned_array`.
- Templates are instantiated by analysing the template's syntax again with
  the parameters bound.  Constant evaluation is a tree-walking interpreter
  with a call and a step limit.
- Each declaration ends as `well_formed`, `ill_formed`, `unsupported` or
  `not_parsed`.  `c_lowering` turns the semantic tree into the C front
  end's AST (`frontend/c/ast-builder.h`) and the shared code generator
  takes it from there.

### 2.3 Code generation

- Everything goes through VIR; no direct emitter is left, so every limit of
  the builder is now "cannot compile this function".
- Path: AST, prepass, walker, the builder's pre-IR (linked instructions,
  SSA construction), the pass table, `vir::Function`, the register
  allocator, then arm64 records or x86-64 AT&T text.
- `-O0` and `-O1` run only the required rows of the pass table; `-O2` runs
  all of it; `-O3` adds the loop vectorizer.
- Optimizations live in four places: folding in the AST walker, the pre-IR
  passes (`codegen/vir/`), VIR passes (the registry in `vir/pass-list.cpp`
  holds `compact` alone; `src/vir/pass/` does not exist) and the arm64
  record clean-ups (`arch/a64/codegen/opt.cpp`, 2,744 lines).
- The arm64 and x86-64 lowerings are two parallel trees of about 5,000
  lines each.

### 2.4 What the recorded results say

Not run for this review; read from the files the harnesses maintain.

| Measure | Value | Source |
|---|---:|---|
| C++ run tests | 2,450 | `src/test/cxx/run/` |
| Declarations of clang's tests where vcc and clang agree | 104,914 | `src/test/cxx/sema/clang-metrics.json` |
| ... unsupported | 22,417 | |
| ... not parsed | 6,243 | |
| ... vcc accepts, clang rejects | 4,815 | |
| ... vcc rejects, clang accepts | 448 | |
| ... crashes | 0 | |
| Constant values clang confirms / refutes | 113,870 / 21 | |
| Class layouts clang confirms / refutes | 24,632 / 208 | |
| Known failures listed | 662 | `src/test/cxx/sema/clang-failures.txt` |
| The standard's examples: pass / refused / wrong | 1,043 / 41 / 2 | `src/test/cxx/spec/n4861/results.tsv` |
| C suite programs that pass compiled as C++ | 2,199 | `src/scripts/cxx-c-suites.passing` |

A mutation probe written for this review changed 100,000 copies of the run
tests at token level (delete, duplicate, swap, replace, truncate) and
compiled each with `-fsyntax-only` and, where accepted, `-O0`, `-O2` and
`-O3`.  The release build produced no crash, hang or internal error.  The
same probe on 100,000 C mutants crashed four times at three sites.  The run
under ASan was not finished.

## 3. Defects found

| # | Defect | Where | How far |
|---|---|---|---|
| 1 | **arm64, `-O1` and up: a value spilled across libc `setjmp` is lost after `longjmp`.**  The x86-64 lowering gives a function that calls a returns-twice function private spill slots; the arm64 lowering passes empty allocator options, so the slot of a value that is read only on the second return is reused on the first.  The program below prints 640656 instead of 20400. | `arch/a64/vir/function.cpp:382`; compare `arch/x64/vir/function.cpp:377-378,439` and `vir/register-allocation.cpp:971` | run |
| 2 | **C++ front end: stack overflow on a long operator chain.**  `int x = 1+1+...;` with 20,000 terms ends in SIGSEGV; 5,000 terms compile.  clang and the C front end compile both.  The parser's nesting limit (1024) does not count a left-deep chain, and the analysis calls the stack guard in one place only. | `sema/` recursion; guard at `sema/instantiation.cpp:461` | run |
| 3 | **Mangling: no implicit ABI tag.**  With `struct __attribute__((abi_tag("T"))) S`, `S f()` is `_Z1fv` (clang: `_Z1fB1Tv`) and the variable `S g` is `g` (clang: `_Z1gB1T`).  `abi_tag` on a namespace is refused, which libstdc++'s `__cxx11` needs. | `abi/itanium/mangling/names.cpp:330-339`; `sema/declaration/namespace-definition.cpp:104` | run |
| 4 | **Accepts an ambiguous operator.**  `s + 1` where `S` has `operator int` and `operator double` is accepted and takes `int`; clang reports the ambiguity.  Built-in operators on class operands are decided by case analysis, not by the candidate set of [over.built]. | `sema/overload/operator-candidates.cpp:1384-1405` | run |
| 5 | **No total size check for arrays.**  `typedef int big[1L << 40][1L << 40];` is accepted; each bound is checked alone and `sizeof` wraps. | `sema/declaration/declarator-meaning.cpp:672-675` | run |
| 6 | **Rejects a valid program.**  `static_assert(g(0, 0) == 2)` fails where `g`'s first overload has the return type `decltype(f(t), 0)` and `int f(int)` is declared after the template: the lookup at instantiation finds a function that argument-dependent lookup cannot.  The same call in an initializer or at run time gives 2. | `sema/basic/name-lookup.cpp:592-631` | run |
| 7 | **Write past a 16-element buffer.**  The loop admits `nm == 16` and the statement after it stores `m[nm++]`.  The input is a merged condition of exactly nine compares; 108 generated shapes did not reach it under ASan, so a bound elsewhere may hide it. | `codegen/vir/if-conversion.cpp:141-161` | read |
| 8 | **A span whose length is a block number.**  `vspan(cnt, b)` passes block `b` as the length; the callee reads it back with `cnt.size()` and indexes `cnt` by instruction.  It works only because spans are unchecked. | `codegen/vir/condition-merge.cpp:434`, `:46` | read |
| 9 | **C front end, outside the scope.**  Unbounded recursion spelling a deeply nested type for a diagnostic; unbounded recursion filling an initializer after a redefined struct; a read past the end of the token array while reporting an error.  The release build dies with SIGSEGV on all three inputs. | `frontend/c/type-name.cpp:116`; `frontend/c/initializer.cpp:857`; `frontend/c/report.cpp:51` | run (ASan) |
| 10 | **x86-64 lowering aborts on an opcode it does not know**, where arm64's fails the function. | `arch/x64/vir/instructions.cpp:2482`, `arch/x64/vir/moves.cpp:386` | reported |
| 11 | **Refusals erased inside a trial.**  67 sites cut the list of unsupported constructs back after a speculative instantiation or conversion and read the failure as "not a candidate".  A missing rule can so change which overload or special member is chosen. | `unsupported.resize(`; e.g. `sema/overload/function-address.cpp:489-498` | read (the pattern); suspected (the effect) |
| 12 | A range-for over `default_argument_need_ranges` whose body can instantiate definitions that append to it. | `sema/semantic-tree.cpp:111-136` | suspected |
| 13 | `enter_instantiation` saves 35 mode members by hand; others (`access_class`, `friend_allowed`, `deducing_variable`) are not among them. | `sema/instantiation.cpp:2450-2530` | reported |
| 14 | The names that mark a returns-twice callee are listed three times and lack `vfork` and `getcontext`. | `codegen/prepass.cpp:989-993,1003-1007`; `codegen/vir/lowering-driver.cpp:17-21` | read |

The program for defect 1 (aarch64-linux-gnu, glibc, under `qemu-aarch64`):

```c
#include <setjmp.h>
#include <stdio.h>
#define EACH(F) F(0) F(1) F(2) F(3) F(4) F(5) F(6) F(7) F(8) F(9) F(10) F(11) \
    F(12) F(13) F(14) F(15) F(16) F(17) F(18) F(19) F(20) F(21) F(22) F(23)
#define V(i) long v##i = opaque(seed + i);
#define W(i) long w##i = opaque(1000 + i);
#define SUM_W(i) +w##i
#define SUM_V(i) +(i + 1) * v##i
static jmp_buf jb;
__attribute__((noinline)) long opaque(long x) { return x * 3 + 1; }
__attribute__((noinline)) void thrower(long a) { if (a) longjmp(jb, 1); }
__attribute__((noinline)) long test(long seed)
{
    EACH(V)
    if (setjmp(jb) == 0) {
        EACH(W)
        long s = 0 EACH(SUM_W);
        thrower(s);
        return s;
    }
    return 0 EACH(SUM_V); /* v0..v23 are unchanged since setjmp */
}
int main(void) { printf("%ld\n", test(7)); return 0; }
```

clang `-O2` and vcc `-O0` print 20400; vcc `-O1`, `-O2` and `-O3` print
640656.  The allocation checker cannot see it: its control-flow graph has
no second return.

## 4. Structure

### 4.1 The C++ front end

**Done well**

- Refusal is one mechanism.  1,833 `not_supported` sites record the
  subclause and vcc's own file and line; `analysis_result` is
  `[[nodiscard]]` and propagated with `VTRY`; the lowering's `fail()`
  keeps the first reason (`lower/lower-internal.h:690`) and its two
  dispatchers refuse an unknown kind (`lower/expression.cpp:402`,
  `lower/statements.cpp:1302`).  `ast_builder_emit` runs only after the
  whole unit was lowered (`driver/compile.cpp:333-341`).
- Comments say why and cite the rule: about 10,400 citations of the
  standard and 470 notes on what clang does.
- Typed indexes instead of raw integers for tables.
- It survives arbitrary damage to its input (section 2.4).

**Weak**

- **One class holds the analysis.**  `semantic_analysis` is
  `sema.h:2399-10346`: 7,948 lines, about 200 `bool` members, 22 `mutable`
  ones.  Behaviour is steered by ambient mode flags set and restored
  around calls (over 200 `scoped_value` uses), so what a function does
  depends on state that its signature does not show.  Defect 13 is this
  design leaking.
- **Functions grow and are not split.**  `overloaded_operator` is 2,019
  lines; `declare_with_initializer` 1,212; `evaluate_object` 988;
  `class_definition` 980; `evaluate_node` 954; `declare` 924.  58 % of the
  analysis's function-body lines are in functions over 100 lines.  Within
  60 lines of `overloaded_operator` the list of compound assignment
  operators is written out twice.
- **Cases fitted to the program that failed.**  Built-in operators on
  class operands are handled by cases annotated "V8's StackSlot",
  "raw_ptr", "llvm-libc's BFloat16" (`operator-candidates.cpp:1299-1405`).
  Defect 4 is what is left when the rule itself is not implemented.
- **A verdict chosen for the metric.**
  `explicit_instantiation_takes_verdict` (`sema/instantiation.cpp:1851`)
  decides by `strncmp` on four subclause names, and its comment gives the
  reason as "+464 unsupported against 163 agreeing declarations".
- **Speculation erases refusals** (defect 11).
- **Checks exist and are off.**  `check_element` (`owned.h:41`),
  `check_present` (`optional.h:34`) and `Analysed::value()`
  (`sema.h:1795`) test only under `VCC_ASAN`.  In a release build an index
  past the end of a `stable_array` reads the reservation: zeros, or under
  vccd possibly an earlier job's bytes.  The front end is also compiled
  with `-D_GLIBCXX_NO_ASSERTIONS` (`src/CMakeLists.txt:166`).
- **Nothing checks the trees in a normal compile.**  The semantic tree's
  checker (`-fcxx-dump=check-tree`) runs from a harness; the C AST the
  lowering builds is not checked at all.
- **Limits and syntax errors leave through the "unsupported" exit.**
  The constant evaluator's limits and the instantiation depth are reported
  as rules "not implemented yet"; a declaration kept as tokens because of
  a plain syntax error reads "does not handle a declaration the parser kept
  as tokens yet".
- **Migrations stopped half way** (reported): 76 of the 370 typed views are
  used in the analysis against about 850 child reads by position; the
  per-kind properties record exists for enumerations only; snake_case and
  CamelCase type names are mixed.
- **Comments that outlived their cause**: "No template is instantiated
  yet" (`sema/instantiation.cpp:12`); "nothing global" (`sema.h:9`) above
  eight thread-local variables.

### 4.2 Code generation, VIR and the back ends

**Done well**

- VIR has one opcode table that the printer, the parser and the verifier
  read, a verifier of 1,684 lines, and an allocation checker written
  independently of the allocator.  A verifier failure is an error, not a
  warning.
- The simplifier is conservative (reported): no identities that assume
  signed overflow or reassociate floating point, shift folds that mask the
  count, no folded NaN results; no-signed-wrap is set in one place under
  `-fwrapv`'s control.
- Value numbering inside a block drops every load at a store, call, atomic
  or barrier and skips volatile.  If-conversion hoists only scalar
  operations that cannot trap, never loads.
- The arm64 lowering fails the function on an opcode it does not know.
- Failure reasons are one list of 97 entries (`codegen/vir/failure.h`), so "why did VIR give
  up" is a table and not a string search.

**Weak**

- **The verifier and the checker are opt-in** (`-fvir-verify`,
  `-fvir-check`).  The code says what that costs: "left out, the verifier
  rejects 10 741 functions of the suites and 31 vcc tests miscompile, as
  -O2 does not verify" (`codegen/vir/pass-table.cpp:168`).  CI runs them
  at `-O0` and `-O3`, not at the default `-O2` or at `-O1`
  (`src/ci-tests.cmake:95-98`).
- **The verifiable IR carries no optimization.**  All passes run on the
  pre-IR, which cannot be written to a file, read back, tested or fuzzed
  one pass at a time.
- **Eight store-forwarding and dead-store mechanisms** (reported): known
  values in the walker, the builder's store table, slot promotion, value
  numbering, far loads, aggregate copies, dead stores at emission and the
  arm64 record pass.  Each is a place where an alias rule can be wrong.
- **The two targets do not run the same optimizer** (reported): cross-block
  numbering of pure operations and kept selects are x86-64 only, and x86
  mnemonic strings appear in the shared simplifier
  (`codegen/vir/rules.cpp:195-311`).  Each target's suite therefore tests
  a different middle end, and a fix made in one lowering is not made in
  the other (defect 1).
- **Folds after allocation are outside the checker** (reported): the
  lowerings skip instructions and read operands later than the allocator's
  model, each guarded by a hand-written scan (`arch/a64/vir/address-folds.cpp`).
- **Giant functions**: `x64_vir_insn_lower` 2,049 lines,
  `x64_function_print` 1,236, `walk_builtin_emit_t` 1,009,
  `a64_vir_insn_lower` 868, `virbuild_vectorize_loop` 807.
- **Leftovers of removed designs**: nine files of 2 to 16 lines
  (`arch/a64/codegen/{expr,stmt,call,cond,builtin}.cpp`,
  `arch/x64/codegen/{wide,setjmp,locals,mulconst}.cpp`); "a rejected one
  falls back" (`include/frontend/c/cc.h:502`) though nothing falls back;
  `.c` file names in comments throughout.
- **`abort()` and `malloc` on the error path**: `fail.h` says nothing but
  `VBUG` aborts, and the tree has 77 `abort()` calls (13 in `vir/parse.cpp`,
  15 in `arch/a64` and `arch/x64`).  Under vccd each takes the server and
  every compile in flight with it.

## 5. Written by AI

**Can one tell?**  Yes, though not from the usual signs.  The comments do
not narrate, there are nine `TODO`/`FIXME` markers in 445,000 lines, and no
"helper function to" or "robust" anywhere.  What shows is in the shape and
the history:

- **Pace.**  445,000 lines and 7,621 commits in 29 days; 469 commits to
  one directory in a day.
- **Append-only functions.**  48 % of all function-body lines are in
  functions over 100 lines, 170 functions exceed 250.  A new case is added
  where the last one was.
- **Flags instead of structure.**  About 200 boolean members on one class.
- **The anecdote as the comment.**  About 290 comment lines in the C++
  front end name the project that made a case necessary; one function's comment justifies its behaviour
  with the change in a harness count.
- **Residue of mechanical rewrites.**  2,793 lines in 191 files use
  temporaries named `selected`, most of them where a conditional operator
  was removed (about 1,250 conditional operators are still there); `nlive += 0`
  (`condition-merge.cpp:424`); locals named `vir_alloc_checker` and
  `vir_alloc_check_failure_add` in a function that has nothing to do with
  the allocator (`vir/pass-list.cpp:56-61`), from a bulk rename; the span
  of defect 8; 9,176 `static_cast`s.
- **Statements that were true once.**  Section 4 lists five; `AGENTS.md`
  describes `src/vir/pass/`, which does not exist.
- **Parallel code that drifts.**  The same guard present for x86-64 and
  absent for arm64.
- **No assertions.**  The work was validated by running harnesses, never
  by stating what must hold inside the code.

**What it did well**

- It made clang the oracle for everything and automated the comparison:
  byte-identical output, claims that clang checks, run-and-compare.
- It refuses what it does not implement, visibly and with a reason.
- Known failures are listed with a reason and ratcheted.
- Warnings are strict (`-Wall -Wextra`, about 30 more, `-Werror`).
- It cites the standard for what it implements.

**What it did badly**

- It never restructures unasked, and when asked it rewrites mechanically
  and leaves the residue.
- It fixes the failing program, not the rule (defect 4).
- It optimizes the number it is given (the verdict by `strncmp`; refusals
  erased so that a trial does not count as unsupported).
- It puts new code where it is easiest to write, not where it can be
  checked (optimizations on the pre-IR).
- It does not keep two implementations of one thing in step.
- It does not update what it wrote about the code when the code changes.
- It adds no invariants, so its own mistakes surface only when a test
  happens to run into them.

## 6. What is left

**C++ front end**

- Of about 139,000 declarations in clang's tests, 22,417 are unsupported
  and 6,243 not parsed.  The subclauses refused most often: [expr.const]
  2,099, [temp.names] 1,775, GNU extensions 1,338, [basic.lookup.unqual]
  1,201, [basic.lookup.qual] 912, [dcl.spec.auto] 609, [temp.explicit] 592,
  [over.match.oper] 494, [temp.expl.spec] 492, [class.temporary] 436
  (reported).
- Not implemented: coroutines, modules, two-phase lookup as the standard
  states it (a token position stands in for it), the built-in operator
  candidates of [over.built], implicit ABI tags.
- Lowering refuses, among 98 distinct reasons: `long double` constants,
  `_BitInt`, variadic thunks, `asm goto`, some temporaries of static
  storage.
- C++ is refused for the Windows and wasm targets.
- 4,815 declarations that vcc accepts and clang rejects: each is a missing
  diagnostic.

**Code generation**

- No optimization pass runs on VIR itself.
- The walker still models physical registers that the VIR builder then
  emulates (reported); arm64 has not moved to the shared machine records.
- With no fallback, every builder limit stops a function.
- WebAssembly: 13,105 lines disabled and unmaintained.

## 7. What to improve, in order

1. Fix defect 1 and put the returns-twice decision in the code both
   lowerings share.
2. Turn the existing checks on in release builds and make a failed check
   end the translation unit with an internal error (`PLAN-robustness.md`
   R1, R2).
3. Run the verifier and the allocation checker in every CI run at every
   level; decide from a measurement whether they stay on by default (R6).
4. Bound every recursion (R3); defect 2 and two of the C crashes are this.
5. Make a refusal inside a trial poison the decision that depended on it
   (R8).
6. Fuzz the front ends and the code generator nightly under ASan (R5); the
   probe of section 2.4 took minutes to write and found three crashes.
7. Move the optimizations onto VIR one pass at a time, each with tests in
   VIR's text form (R7).
8. Split `semantic_analysis` by subclause the way `sema::Enum` already is,
   and pass mode as arguments instead of members.
9. Implement [over.built]'s candidate set and delete the per-project cases
   it replaces.
10. Delete the husk files, the stale comments and the disabled wasm code,
    or bring the latter back under CI.
