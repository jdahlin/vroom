# Plan: the C++ front end straight to VIR (steps CV0-CV9)

Status: in progress, 2026-12-08: CV0 done, CV1, CV2 and CV3 under way.

## Why

The C++ front end (`src/frontend/cplusplus/`) analyses a translation unit
into a semantic tree where every implicit step is explicit, then
`lower/` (14.7k lines, 19 files) rewrites that tree as C's AST through
`frontend/c/ast-builder.h` (757 calls to 103 builder functions), and the
shared C walker (`codegen/walk/`, 9.2k lines, templated over its target,
87 target operations in `walk/target.h`) drives the builder's pre-IR
(`codegen/vir/`: `lower-*.cpp`, `ssa-construction.cpp`, `to-vir.cpp`,
~13k lines) into VIR.  Since PLAN-vir-passes.md moved the optimizer onto
VIR, the pre-IR only builds SSA.

So C++ crosses two representations that were designed for C, and each
C++ concept is said in C's words, then recovered (or not) by the walker.
This plan replaces the path for C++ by one library that builds VIR from
calls designed around C++'s needs, and keeps every program working while
constructs move one by one.  The C walker moves onto the same library
afterwards (CV9); it is not the design's input.

## 1. What `lower/` does today, and what C's AST costs

| File | Lines | Topic |
|---|---|---|
| `initialization.cpp` | 1417 | object initialization, temporaries, full-expressions, references, initializer lists |
| `operators-and-calls.cpp` | 1400 | operators, assignment, calls, conditionals |
| `statements.cpp` | 1359 | blocks, selection, iteration, jumps, asm, `musttail` |
| `lower-internal.h` | 1261 | the `CLowering` class and C node helpers |
| `exceptions.cpp` | 1139 | `throw`, try-blocks, handlers, unwinding destruction |
| `definitions.cpp` | 970 | function and variable definitions, the TU |
| `symbols.cpp` | 828 | symbols, ctor/dtor variants called |
| `static-storage.cpp` | 808 | zero/dynamic/guarded init, `atexit` destruction |
| `vtables.cpp` | 802 | vtables, VTTs, thunks |
| `values.cpp` | 779 | constants, constexpr results as data |
| `types.cpp` | 741 | C++ types as C types (classes as structs, layout given) |
| `virtual-bases.cpp` | 631 | virtual base offsets, construction variants |
| `member-pointers.cpp` | 505 | pointer-to-member representation and calls |
| `typeinfo.cpp` | 497 | RTTI objects |
| `expression.cpp` | 448 | dispatch over semantic node kinds |
| `new-delete.cpp` | 422 | new/delete, array cookies |
| `scopes.cpp` | 275 | destruction order, element loops, constructed flags |
| `debug-names.cpp` | 255 | `-g` names and scopes |
| `psabi.cpp` | 182 | `-Wpsabi` sites |

Where C's AST forces a workaround or loses information:

- **References are pointers** (`lower-internal.h:7-12`): the binding, and
  that the referent is non-null and does not alias a fresh object, is lost;
  every name of a reference becomes a load of an address.
- **Temporaries are compound literals**, full-expressions with
  destructions are statement expressions (`initialization.cpp:915`: "({
  ... destructions; r; }), a glvalue's address held instead of its value").
  Lifetime-extended temporaries need a block-scoped C variable invented for
  them.  The slots are the walker's, sized and placed by C's rules.
- **Cleanups are C `cleanup(f)` variables** (`exceptions.cpp:136, 282,
  454, 505`; PLAN-vir-eh.md "Cleanups are cleanup variables").  Each
  destruction that must run on unwinding becomes a generated C function
  taking `void **g`, plus a guard variable that is cleared when the object
  is complete (`exceptions.cpp:367` `cleanup_body`, `partial_array_cleanup`,
  `scopes.cpp` constructed flags).  An out-of-line function, a guard slot
  and an indirect test per cleanup, where clang emits the destructor call
  in the pad and a flag only for conditional cleanups.
- **try/catch** goes through `ast_builder_try` (`exceptions.cpp:165, 191,
  241`), a C extension node invented for it; `noexcept` and dynamic
  exception specifications are try-blocks with a catch-all or filter
  handler rather than a function attribute and a terminate pad.
- **Comparisons and logical operators are int** in C, converted back to
  bool (`lower-internal.h:13-14`): extra extensions VIR then removes.
- **Conditions that declare, init-statements, glvalue `?:` and comma** are
  rebuilt as blocks and address selections (`lower-internal.h:15-19`).
- **Pointers to members** are a C struct `{void *ptr; ptrdiff_t adj}`
  (`member-pointers.cpp:10-19`) whose calls are open-coded C; the walker
  then passes the pair by C's aggregate rules.
- **Class ABI**: a non-trivially-copyable argument or result must be
  passed indirectly ([abi:calls]); C has no such type, so the lowering
  spells the address argument itself and marks the result object
  (`AstNodeResultObject`, `initialization.cpp`), and the walker must not
  copy it.  `this` adjustment and thunks (`vtables.cpp`) are C functions
  calling C functions, the tail call hoped for rather than stated.
- **Symbols and linkage** (`symbols.cpp`, `static-storage.cpp`): COMDAT
  groups, linkonce_odr/weak_odr and guard variables go through flags on C
  symbols the C front end otherwise does not need.
- **Debug info** (`debug-names.cpp`): classes are C structs to the DWARF
  writer; their template arguments are spelled into a name string, scopes
  are a string prefix, and member functions, references, inheritance and
  access are lost (PLAN-debuginfo.md D4).
- **Diagnostics after lowering** (`psabi.cpp`): `-Wpsabi` is reported by
  the C code generator, so lowering must keep the token of the type
  specifier.
- **Failure**: a construct the C AST or the walker cannot say is
  `lowering_failure` (`lower-internal.h:21-22`) or a VIR refusal
  (`codegen/vir/failure.h`) far from the C++ source.

Each of these is either a cost per compile (two trees built and walked,
generated helper functions, extra slots) or a lost fact.  Per
`RESEARCH-cxx-performance.md`, the front end's budget per token is small;
building and re-walking a second AST is a large share of it on
template-heavy code (Stockfish, V8).

## 2. What C++ needs from a VIR building interface

Start from sema's representation: entities (`entity_table`), types,
`SemanticNode` trees with implicit conversions, constructor calls and
destructions explicit.  The builder must accept these concepts directly.

### Values and places
- `Value` (an SSA value, VIR type) and `Place` (address + type +
  alignment + volatile + TBAA class): every glvalue is a `Place`, a
  reference is a `Place` held in a slot or SSA value, never a C pointer
  with a deref.  `bool` is `i1` in values and `i8` in memory, as clang.
- Locals and temporaries are `slot`s (`SPEC-vir.md`), allocated through
  the builder with size/alignment from sema's layout; nothing re-derives
  layout.

### Object lifetimes and cleanups (clang's `EHScopeStack`)
- `push_cleanup(kind, Place, Destroyer)` / `pop_cleanups(depth)`: a stack
  of cleanups, each a small record (destroy object, destroy array range,
  end catch, guard abort, call `operator delete` on a failed new, restore
  value), not a generated function.
- `normal` and `eh` flags per cleanup, as clang's
  `NormalAndEHCleanup`; a cleanup becomes *conditional* only inside a
  conditional branch of a full-expression (then it gets an `i1` flag slot,
  which `promote` turns into SSA).
- Branch-through: `break`/`continue`/`return`/`goto` leave scopes by a
  builder call `jump(target)` that emits the normal paths of the cleanups
  between; one shared exit block per cleanup scope with a destination
  selector only when two or more jumps cross it (clang's
  `cleanup.dest.slot`; most functions need none).
- Lifetime-extended temporaries: a cleanup pushed into the enclosing
  scope rather than the full-expression's.
- `lifetime.start/end` markers on slots (needed for stack coloring later;
  optional in CV2).

### Exceptions as control flow (`PLAN-vir-eh.md`, VIR 8.8)
- A call made while an EH cleanup or handler is active is an `invoke`
  whose unwind edge goes to the *current* landing pad; the builder keeps
  the pad per cleanup-stack depth and builds it lazily (clang's
  `getInvokeDest`).  The `landingpad` clauses (`cleanup`, `catch @_ZTI`,
  filters) come from the handlers above in the scope stack.
- `throw` is calls to `__cxa_allocate_exception` / `__cxa_throw`
  (noreturn), with a cleanup that frees the exception if its
  initialization throws.  try/catch: a dispatch block comparing the
  selector with `llvm.eh.typeid.for`'s equivalent (a VIR constant of the
  type info), then `__cxa_begin_catch` with an end-catch cleanup.
- `noexcept` functions: a terminate landing pad (clang's
  `getTerminateLandingPad`), not a try-block.
- Function attribute `nounwind` from sema's exception specification and
  the existing "mutually recursive functions cannot throw" analysis
  (`definitions.cpp:804`), so calls to them are plain calls.

### Itanium class ABI (one module, clang's `ItaniumCXXABI`)
- Argument and return classification per *C++ type*: `indirect` for a
  class that is not trivially copyable for the purpose of calls
  ([class.temporary]/3, [abi:calls]), else the target's C classification
  of the layout.  The result object is the caller's `Place` passed as
  `sret` (`x8` on AAPCS64), constructed in place (no copy).
- `this` adjustment, virtual calls (load vptr, slot, call), thunks as
  VIR functions ending in a `musttail`-style tail call, covariant return
  thunks.
- Constructor/destructor variants (C1/C2, D0/D1/D2) and VTT parameters;
  emitting C2 = C1 as an alias when there are no virtual bases.
- Vtables, VTTs, RTTI, typeinfo names: data objects of relocations
  built by the same module as now (`vtables.cpp`, `typeinfo.cpp`), only
  written as VIR/object data instead of C initializers.
- Member pointers: `{ptr, adj}` as two VIR values with the AArch64 and
  x86-64 encodings in one place; calls through them as builder code, not C.
- `new`/`delete` with array cookies and `operator delete` cleanups.

### Linkage
- Per symbol: linkage (external, internal, linkonce_odr, weak_odr,
  available_externally), visibility, COMDAT group (a vtable with its
  VTT and RTTI; an inline variable with its guard), section, alignment.
  The object writer already has COMDAT for COFF and ELF groups.
- Guard variables: `__cxa_guard_acquire/release/abort` with an
  acquire-load fast path ([stmt.dcl]/4, [abi:once-ctor]); the abort is an
  EH cleanup on the stack.  Thread-local: `_ZTW`/`_ZTH` wrappers.

### Constants
- Constexpr results and static initializers as data: sema's evaluator
  produces values (`values.cpp`); the builder writes them as a data
  object with relocations (an `APValue`-like record → bytes + relocations),
  never as an initializer expression the C side folds again.

### Debug info (`PLAN-debuginfo.md`)
- Locations: every builder call takes the current `SourceLocation`
  (today's `Located` RAII, kept), and inlined-at later.
- Variables: `dbg.declare` of a slot with the *C++ type*: the DWARF
  writer gets classes with members, bases, methods, template parameters,
  references, namespaces as DIEs, not a spelled name (D4 then becomes
  simple).

## 3. The shared, front-end-neutral library

Name it `virgen` (`src/codegen/gen/`, header `include/codegen/gen.h`).
It contains what does not depend on the source language, extracted from
the walker's target operations and `codegen/vir/lower-*.cpp`:

| Part | Today | Interface |
|---|---|---|
| Function, blocks, slots, values, locations | `lowering-driver.cpp`, `preir.cpp`, `to-vir.cpp` | build VIR directly with `vir.h`'s construction API and `edit.h`; no pre-IR |
| Calling conventions AAPCS64, Apple arm64, SysV x86-64, Win64 | `lower-call.cpp` (2.1k), `arch/*/codegen/abi*.cpp` | `classify(layout)` → `ArgInfo` (direct regs, split, indirect, sret, byval, ignored); prologue/epilogue mapping; front ends pass layouts, never C types |
| Aggregates by value, copies, zeroing | `lower-memory.cpp` | `copy(Place, Place, size)`, `zero(Place)` |
| va_arg, va_start/copy/end | walker + `lower-call.cpp` | per target |
| Atomics (C11 and GNU builtins, `std::atomic`'s builtins) | `lower-value.cpp` | `atomic_load/store/rmw/cmpxchg(order)` |
| Inline asm | `lower-asm.cpp` (1.3k) | constraints already parsed by the front end, operands as `Value`/`Place` |
| Builtins | `builtins-bit.cpp`, walker, `builtin-registry.h` | one table: builtin id → builder routine; both front ends call it |
| Soft float (binary128, x87 long double, `_Float16`) | `lower-soft-float.cpp` | arithmetic ops on VIR types; lowering to helper calls stays a VIR concern |
| Integer division by constants, shifts | `walk/division-*.h`, `shift-counts.cpp` | VIR passes or builder ops |
| Cleanup stack, landing pads, invoke | `codegen/vir/exceptions.cpp`, walker's `cleanup_nodes` | the section-2 cleanup API; C uses it for `cleanup(f)` and `-fexceptions` |
| Debug locations and variables | walker | as section 2 |

Rule: the library knows layouts, VIR types and target ABI, never a
front end's AST.  C++-only knowledge (Itanium class ABI, mangling,
vtables, RTTI, guards) lives in `frontend/cplusplus/vir-build/` (new) and
calls the library.  The C walker becomes a second client in CV9.

## 4. SSA construction

Option A: every local is a slot; the front end emits loads/stores; VIR's
`promote` (`vir/pass/slot-promotion.cpp`) builds SSA.  Option B: build
SSA directly (Braun et al.'s on-the-fly algorithm: sealed blocks,
incomplete block parameters), as Cranelift's frontend and the old
pre-IR's `ssa-construction.cpp` do.

Recommendation: **A for C++, with two cheap shortcuts.**
- Clang does A (allocas + mem2reg/SROA), and it keeps the front end free
  of SSA bookkeeping across cleanups, landing pads and `goto`; `promote`
  already exists, is verified and covers the address-not-taken locals.
- Shortcut 1: values that are never named after definition (temporaries
  of scalar type, conditions, the result of a call used once) are emitted
  as SSA values directly, never slots; most of a C++ expression tree is
  this.
- Shortcut 2: `-O0` keeps slots and runs no `promote` (as clang `-O0`),
  which is also what debuggers want.
- Cost: `promote` is one pass over the function with dominance frontiers
  already computed for other passes; the pre-IR's SSA construction, which
  this removes, costs the same order today.  P10 of PLAN-vir-passes.md
  (pipeline +58% instructions on SQLite -O2) is the place to measure it;
  CV2's gate (below) is the plan's one performance threshold: user-mode
  instructions of full `v++ -c` compiles grow by at most 0.5%, since the C AST build and the walk go away.
- Option B stays possible later inside the library (a `Variable` API) if
  `promote` shows up in profiles; the front-end interface does not change.

## 5. Clang's structure: what to copy, what to avoid

Copy:
- `CodeGenFunction` per function emitting over the AST directly
  (`EmitScalarExpr`/`EmitLValue`/`EmitAggExpr` split by value category):
  in vcc, three entry points over `SemanticNode` — `value`, `place`,
  `into(Place)` (aggregate/class prvalue into its result object).
- `CGCall`'s `CGFunctionInfo`: one classification per signature, cached
  (vcc: by `FunctionType` index), used for both definition and call.
- `CGCleanup`'s `EHScopeStack`: cleanups as records on a stack, lazily
  built landing pads, branch-through with a destination selector only
  when needed, conditional cleanups with flags.
- `ItaniumCXXABI` as one place for the class ABI (and nothing else):
  ctor/dtor variants, vtable layout use, thunks, guard variables, member
  pointers, `this` adjustment, RTTI emission.
- `CGDebugInfo` fed from the semantic types.

Avoid:
- A second language-neutral AST, or emitting a lowered C++ (Clang
  doesn't; we do today).
- Clang's `CodeGenModule` deferred-emission maze: vcc's sema already
  knows which entities are odr-used; emit in sema's order with one
  worklist for inline/template functions referenced.
- Building IR that relies on later passes to clean up what the front end
  knew (e.g. clang emits `bool` round trips and `cleanup.dest` switches
  that SimplifyCFG removes); with the cleanup stack's "only when needed"
  rules the VIR is close to final at -O0.
- Virtual `CGCXXABI` for one ABI: we have Itanium (and later MS for
  Windows MSVC? not planned); a plain module, no vtable.

## 6. Migration

Both paths coexist: the driver picks per *function*.  A function the new
path cannot build yet falls back to `lower/` for that function (as today
the TU), so each step moves constructs and the suites stay green.  The
fallback exists only during this plan; the end state has none (AGENTS.md:
no fallback in VIR).  `-fvir-cxx=off|on|only` (developer option, one of the `-fvir-*` aids)
selects, and CI runs `only` for the constructs already moved to catch
silent fallback; `-fvir-report` prints each function not prebuilt with the reason.

Each step's gate: vtest suite cxx-run -j 2 -O 0123`, `src/scripts/vcc-abi.py`
(cxx cases), `vtest suite cxx-mangle-unit`, `src/scripts/vcc-eh.py -O 0123` (both
targets) and `--lsda`, `vtest suite cxx-run`, `vtest suite cxx-debug-lines`,
`src/scripts/stockfish/run.py` (node count = clang's, and its compile CPU
time), user-mode instructions of full `v++ -c` compiles of
`src/test/cxx/run` against a run saved before the step
(`src/scripts/cxx-fe-bench.py --compile 2 --vflags -fvir-cxx=on --save F`, then
`--against F`; budget +0.5% per step, net negative at CV8), V8 d8 TUs
(`src/scripts/v8/run.py` on a sample, `link.py` smoke) at CV5 and CV8.

### CV0 Plan and baseline
This document, and where a C++ compile's time goes today.  Status: done
2026-12-08.

Baseline (perf, self time by stage, x86-64 host, this branch's `v++`,
Stockfish 17.1 TUs, `-x c++ -std=c++17` against libc++):

| TU, level | lex/pp/parse/sema | `lower/` | C AST | walker | pre-IR | VIR + back end | libc etc. |
|---|---|---|---|---|---|---|---|
| search -O0 | 75.6% | 2.5% | 3.1% | 0.8% | 1.3% | 5.9% | 10.9% |
| search -O2 | 63.7% | 2.4% | 2.6% | 1.7% | 3.6% | 18.0% | 8.0% |
| position -O0 | 81.5% | 3.6% | 2.0% | 0.3% | 0.8% | 2.9% | 8.8% |
| position -O2 | 74.4% | 3.7% | 2.6% | 0.9% | 1.4% | 7.8% | 9.4% |
| movepick -O2 | 84.9% | 0.8% | 3.0% | 0.4% | 0.2% | 1.7% | 9.0% |

The path this plan replaces (`lower/`, C's AST, walker, pre-IR) is 5-10%
of a TU's time.  Peak memory of search.cpp: 113 MB at `-fsyntax-only`,
125 MB with `-c` at -O2 (0.35 s vs 0.54 s): all of code generation is
~12 MB and ~0.2 s.  So the gain of this plan is correctness, the facts C's
AST loses and the lines removed; speed and memory gains are bounded by
those shares and are not its reason.  The gate is the one threshold
above: +0.5% instructions per step on full compiles, net negative at CV8.

### CV1 The library's skeleton from the pre-IR's back half
`src/codegen/gen/`: function/blocks/slots/values building VIR directly,
locations, the target calling-convention classification from
`lower-call.cpp` as `classify(layout)` with an ABI table per target, and
`copy/zero`.  The C walker still uses the pre-IR; the library is tested
by `virtest`-style unit tests and by `src/scripts/vcc-abi.py`'s C cases through
a tiny test client.  Status: in progress.  Done (2026-12-08):
`include/codegen/gen.h`, `codegen/gen/function-builder.cpp` (module
`mod_gen`): values, places, labels, scalar signatures (one register piece
per group), loads, stores, arithmetic, comparisons, conversions, branches,
returns, traps and direct calls, written as VIR's builder form and
canonicalised; `PrebuiltFunctions`, the functions a front end built while
its analysis was alive, which the code generator compiles in place of a
symbol's body (`codegen/vir/build-attempt.cpp`: the walker's state for the
lowering, then the pass table from `canon`).  Checked: `virtest
--selftest` builds a loop and a conversion function and runs them in VIR's
interpreter against C's results.  Since then `classify` covers aggregates
in registers and memory on AAPCS64, Apple arm64 and SysV x86-64, and
`copy`/`fill` exist (CV3).  Left: the cases `classify` refuses (misaligned
or overlapping fields, vectors, x87, Windows x64).

### CV2 Scalar C++ functions
`frontend/cplusplus/vir-build/`: functions whose bodies use only scalars,
references, pointers, control flow (no class objects with non-trivial
destructors, no exceptions).  Value/place/into split; references as
places; bool as i1; declarations in conditions as scopes.  Gate as above,
plus: these functions produce VIR that `-fvir-verify` accepts and, at
-O2, identical code to today's path on `cxx/run` (`vcc-same.py`-style
check by function).  Status: in progress.  Done (2026-12-08):
`frontend/cplusplus/vir-build/` (`codegen.h`, `function-internal.h` and one file per topic of the emitter: `layout.cpp`, `vectors.cpp`, `function-body.cpp`, `calls.cpp`, `wide.cpp`, ...) builds a
function whose parameters, locals and result are arithmetic, enumeration
or pointer scalars: blocks, declarations, if, while, for, do, break,
continue, return; constants, lvalue-to-rvalue, integral, floating and
boolean conversions, unary and binary operators (no pointer arithmetic),
&&, ||, ?:, comma, assignment and compound assignment, ++/--, direct calls
of non-builtin, non-variadic functions of scalars.  Everything else is
refused with its reason; with `-fvir-cxx=on` the function is then compiled
from its C lowering, with `only` the reason is an error.  The C body is
still made (callers' inlining reads it).  Not with `-g`, the stack
protector, instrumentation, `-fwrapv` or for Windows (the walker's work
around a body).  Checked: vtest suite cxx-run -j 6 --vflags -fvir-cxx=on`
10144/10144 (2536 programs, -O0..3); 1037 of the 7220 functions of
`src/test/cxx/run` at -O2 are built directly.  Then (2026-12-08):
references (parameters, results, locals, members), `this` and member
calls, data members, globals, `&`, subscripts, pointer arithmetic;
`-fvir-report` says why a function was not prebuilt.  Then: switch,
calls through pointers, if constexpr, if consteval, init-statements,
pointer/integer casts, non-virtual base conversions, virtual table pointer
stores; over `src/test/cxx/run` (arm64 -O2) 7862 functions are built
directly (virtual calls too), 2800 refused.  Then: variadic calls,
string literals and predefined names, std::move and its kin, calls of
noinline, noreturn, nothrow and library functions: 2242 refused.  Next:
compiler builtins, variadic definitions, landing pads (CV4), then make
`on` the default.

### CV3 Class objects without exceptions
Trivially copyable classes by value through `classify`, non-trivial ones
indirect with result objects in place; constructors/destructors and their
variants; the cleanup stack for normal paths (scopes, temporaries,
lifetime extension, branch-through); member pointers.  Status: in
progress.  Done (2026-12-08): class and array locals (aggregate, zero,
copy and constructor initialization), constructor bodies with member
initializations, destructor bodies, destructors of locals at block end,
break, continue and return; `codegen::gen::classify` (AAPCS64, Apple
arm64, SysV x86-64) from a flattened layout, classes passed and returned
by value (registers, memory, sret, multi results); a class non-trivial
for calls by a temporary's address.  Without landing pads a call that
may throw is refused where a destructor would have to run.  Checked:
`cxx-run.py -O 0123 --vflags -fvir-cxx=on` 10144/10144; over
`src/test/cxx/run` (arm64 -O2) 5746 functions are built directly,
refusals 15524 -> 4442.  Next: full-expression temporaries with
destructors, non-trivial results in the callee (copy elision), unions,
bit-fields, base classes in lists.

### CV4 Exceptions
The EH half of the cleanup stack, invoke and landing pads, throw,
try/catch, `noexcept` terminate pads, partial array destruction,
`new` failure cleanups, guard abort.  `vcc-eh.py --lsda` against
clang++'s tables per function, with no `pass*` difference allowed for a
function built directly.  lower/'s EH (the generated cleanup functions,
`ast_builder_try`) stays as the per-function fallback until CV8 removes it.  Status: in
progress.  Done (2026-12-08): calls made with locals to destroy are invokes
to cleanup landing pads, and calls in a noexcept function unwind to a
terminate pad (ELF with unwind tables); 2062 functions of cxx/run refused.
Checked: `vcc-eh.py --vflags -fvir-cxx=on` 240/240.  Left: throw, try,
partial construction (arrays, new, delegating), destructors' epilogues.
Then constructors' members and bases, non-trivial results, constant static
locals, class conditionals and more, then full-expression temporaries and
some builtins: 17 refused.  Then (`-fwrapv`, volatile bit-fields,
constant polymorphic lists and more): none of `cxx/run` refused at arm64
-O2.  (Until the VIR inliner, below, plain `static inline` calls were not
inlined in a directly built function.)

### CV5 Virtual dispatch and class data
Virtual calls, `this` adjustment, thunks, vtables/VTTs/RTTI written as
data objects, virtual bases, `dynamic_cast`/`typeid` calls.  V8 sample.
Status: not started.

### CV6 Static storage and linkage
Guarded and dynamic initialization, `__cxa_atexit`, thread-locals,
COMDAT groups and linkonce/weak_odr from the entity, constexpr results as
data with relocations.  Status: not started.

### CV7 The rest of the language surface
Builtins through the shared table, atomics, inline asm, va_arg,
vector extensions, `musttail`, `-Wpsabi` reported from `classify`.
Status: not started.

### CV8 Debug info from C++ types; remove `lower/`
DWARF variables and types from sema's types (PLAN-debuginfo.md D4 on the
new path).  When `-fvir-report` prints no `not prebuilt` line on cxx/run, the C++
suites, Stockfish, json, Highway and V8's d8 TUs: delete `lower/`, the
fallback and the option, and every `ast-builder.h` include in
`frontend/cplusplus/`.  Report net lines.  Status: not started.

### CV9 The C walker on the library; remove the pre-IR
Rewrite `codegen/walk/` as a client of `codegen/gen/` (C's AST →
library calls), then delete `codegen/vir/{preir,ssa-construction,
ssa-dominators,to-vir,lower-*,preir-check}.cpp`.  Gate: the full C
suites at -O0..3 on both targets, `vcc-same.py`, kernel build and boot,
PostgreSQL, SQLite, zlib parity.  Status: not started.

### Inlining: needed before `on` is the default
Status: built (2026-12-08, `vir/inline.cpp`; `PLAN-vir-inline.md`), the gate
not yet met.

Measured (x86-64, Stockfish general-64 `-O2`, `bench 16 1 N default depth`;
depth 8 is much loading the network, depth 13 search):

| | `off` | `on` before | `on` now |
|---|---|---|---|
| depth 8 cycles:u | 4.73 G | 9.8 G | 5.23 G |
| depth 8 nodes/s | 181k | 80k | 177k |
| depth 13 cycles:u | 76.7 G | | 80.8 G (+5%) |
| depth 13 nodes/s | 149k | | 139-145k |

With it came, for the direct builder: constant divisions, remainders and
shifts folded and divisions by powers of two made shifts (it folds no
constant expressions itself), and x86-64's block copies from sources aligned
2 or 8 as moves, not `rep movsb` (the alignment bit was read as volatile).

What is left of the gap is not calls: register allocation in the large
network-reading function (a loop's index spilled where `off` keeps it), and
small differences across `transform`, the accumulator updates and search.
Gate: Stockfish's nodes/s and cycles with `on` no worse than with `off`.

Measuring: `-g` declines every function, so `src/scripts/stockfish/run.py -g`
and `src/scripts/perf-diff.py` compare two identical builds.  Compare non-`-g`
builds by symbol (`perf report`) until CV8.

## Decisions (owner, 2026-12-08: all six recommendations accepted)

1. **Per-function fallback during migration** (section 6): decided, per
   function (`-fvir-cxx=on`), removed at CV8.
2. **SSA**: decided, locals as slots and VIR's `promote`, scalar
   temporaries as SSA values directly (section 4).
3. **-O0 / -O1 for C++**: decided, VIR at every level, as C; no direct
   emitter for C++.
4. **The library**: decided, `src/codegen/gen/` (`include/codegen/gen.h`,
   namespace `codegen::gen`, module `mod_gen`).
5. **Order of CV9**: decided, the C walker is rewritten onto the library
   right after CV8 (recommended: the interface is designed from C++'s
   needs first, and the walker keeps working untouched until then; the
   two calling-convention paths live side by side only for CV1-CV8).
6. **Windows (MinGW)**: decided, Win64 classification belongs to CV1; SEH
   unwinding for C++ exceptions stays out of scope, as in PLAN-vir-eh.md.
