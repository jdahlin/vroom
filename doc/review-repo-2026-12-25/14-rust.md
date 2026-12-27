# Rust front end (`src/frontend/rust/`, `src/include/frontend/rust/`) — review notes

Reviewed at 1a884b98a4 by reading only.  Supersedes the partial
`build/review/08-rust.md`; its four raw findings are settled below
(PERF 1, MEMORY 1, MEMORY 2, OWNERSHIP 1).

## Coverage

25,779 lines in 46 files plus `doc/PLAN-rust.md` (350).

Read in full (this pass): `doc/PLAN-rust.md` lines 1-300, `unit.h` (284),
`lower.h` (395), `syntax.h` (835), `intrinsics.h` (73), `object.h` (63),
`object.cpp` (165), `compile.cpp` (108), `include/frontend/rust/compile.h`
(39), `lower.cpp` (662), `lower-calls.cpp` (720), `lower-expressions.cpp`
(729), `lower-control.cpp` (588), `lower-patterns.cpp` (233),
`lower-arithmetic.cpp` (343), `lower-statics.cpp` (568), `evaluate.cpp`
(502), `objects.cpp` (454), `constant.cpp` (592), `layout.cpp` (297),
`check-calls.cpp` (640).

Read in large part: `traits.cpp` (973: lines 60-130, 186-242, 560-973),
`program.cpp` (671: 14-140, 425-671), `check.cpp` (1053: 1-200, 760-1053),
`types.h` (341: 20-341), `program.h` (401: 300-401), `checker.h` (277:
150-277), `lower-wide.cpp` (269: 1-200), `mangle.cpp` (353: 1-140),
`check-patterns.cpp` (506: 150-506), `unit.cpp` (284: 16-120, 231-284),
`names.cpp` (651: 60-135, 200-240).

Sampled by grep and short excerpts only (the earlier reviewer had read
these in full without recording findings; I did not re-read them):
`types.cpp` (672), `check-expressions.cpp` (1151; 868-925 and 1000-1020
read), `check-control.cpp` (398; 135-165 read), `parse-format.cpp` (603;
1-65), `parse-builtin-macros.cpp` (178; 1-60).

NOT read at all in this pass: `lexer.cpp` (688), `parse-items.cpp` (1727),
`parse-expressions.cpp` (955), `parse-types.cpp` (653), `parse-macros.cpp`
(919), `macros.cpp` (515), `macros.h` (113), `parser.h` (310),
`check-closures.cpp` (537), `exhaustive.cpp` (307), `prelude.cpp` (1984, Rust
source text of the stand-in core), `lower-wide.cpp` 200-269, `mangle.cpp`
140-353, `doc/PLAN-rust.md` 300-350.  For these only repo-wide greps were
run (thread_local/static state, lambdas, `?:`, std containers,
`is_named(..., "...")`, `unsupported(`, depth limits, `pool.` uses).
The lexer, parser and macro expander therefore have no findings of their
own here beyond record sizes and what the greps show.

Outside the module, read for context only: `vir/vir.cpp` 34-100
(`ContextScope`), `vir/interpret.cpp` 2250-2300 (`call_function`),
`include/codegen/gen.h` (declarations only), the function list of
`frontend/cplusplus/sema2/lower/wide.cpp`.

## State of the module

A compact, consistently written front end: small functions (the largest is
190 lines), no global or thread-local state at all (everything hangs off a
`Unit` that lives for one `rust::compile` call), no conditional operator, one
comparator lambda, no allocating std container, every unsupported construct
funnelled through `Unit::unsupported` (63 call sites) rather than guessed.
It builds VIR through the shared `codegen::gen::FunctionBuilder` and
`PassingRules`, emits through the C front end's `ast-builder`, and uses the
shared integer arithmetic for folding.  Its weaknesses are structural and all
come from one design choice, documented in the plan: a function body is
type-checked once per instance, like a C++ template, with the results written
into the one syntax tree.  On top of that nothing in trait resolution, type
conversion or signature computation is memoised, and the crate's arena doubles
as scratch memory for every query, so both time and memory grow with the
number of queries rather than with the size of the program.  With the stand-in
prelude (2k lines) this is invisible; with real `core` (85k lines, hundreds of
impls per trait, the stated goal) it is the thing that will dominate.
`doc/PLAN-rust.md` "Known gaps" is unusually honest and already records
several items found here; those are marked KNOWN.

What it shares / what it re-implements, in one table:

| Concern | Shared | Own |
|---|---|---|
| VIR building, ABI passing, runtime helpers | `codegen/gen.h` (`FunctionBuilder`, `PassingRules`, `Runtime`) | the "value form" layer above it (`Form`, `load/store/spill`, `call` with pieces: `lower.cpp:424-603`, `lower-calls.cpp:15-84`) |
| Object output | `frontend/c/ast-builder.h` (`cc::Context`, raw data, prebuilt functions) | `object.cpp` (165 lines, thin) |
| Compile-time evaluation | `vir::run_program`; `common::integer_operate/integer_extend` | `constant.cpp`'s walker (KNOWN, plan "second evaluator") |
| Identifiers | `common::StringIndex` hash | own name table (`Unit::names`), not `common/intern.cpp` |
| Lexer | nothing | `lexer.cpp` (scalar, 80-byte tokens), not `frontend/lex/` |
| Arena | `cplusplus::heap_malloc` | `Pool` (KNOWN, plan: "not `common/region.h`'s") |
| Diagnostics | nothing | `Unit::report` (KNOWN, plan: "not through `diag/`") |
| Mangling | nothing (Rust v0 is a different scheme from Itanium; legitimate) | `mangle.cpp` |
| 128-bit integers | `FunctionBuilder::Words`, `shift_words`, `Extended::Int128` | add/sub/mul/compare/convert on two words (DUPLICATION 1) |

## DUPLICATION

### [medium] [CONFIRMED that both exist; SUSPECTED identical] 128-bit arithmetic on two words written per front end
`src/frontend/rust/lower-wide.cpp:38-200` (`wide_compare`, `wide_arithmetic`
with the carry compare, `wide_multiply` with `multiply_high`, `wide_convert`
choosing `Runtime::Fix*ti`/`Float*ti*`) does on `FunctionBuilder::Words` what
`src/frontend/cplusplus/sema2/lower/wide.cpp` (680 lines: `wide_operation`,
`wide_compare`, `wide_convert`, `wide_from_scalar`, `wide_shift`) and
`src/frontend/cplusplus/vir-build/wide.cpp` (990 lines) do for `__int128`.
Only `shift_words` lives in `gen.h`.  Harm: three places to fix a carry or
helper-selection bug; Rust additionally has the overflow-reporting variants
that C++ `__builtin_*_overflow` needs too.  Smallest fix: move
add/sub/mul/compare/to-and-from-scalar on `Words` (with an optional overflow
result) into `FunctionBuilder` next to `shift_words`, and have the three
callers keep only their own value representation.  To settle "identical":
diff the bodies of `Lowering::wide_operation`/`wide_compare` against
`lower-wide.cpp:38-123`.

### [low] [KNOWN] second constant evaluator, own arena, own diagnostics
`doc/PLAN-rust.md` "Known gaps": `constant.cpp` beside
`common/constant-arithmetic.h` (it does call `integer_operate`/
`integer_extend`, `constant.cpp:22,183`; shifts, bit operations and compares
are hand-written at `:230-262`); `Pool` (`unit.cpp:19-47`) beside
`common/region.h`; `Unit::report` (`unit.cpp:231`) beside `src/diag/`.

### [low] [CONFIRMED] fixed strings turned into `OwnedArray<char>` by five private loops
`lower.cpp:169-175` (`c_function`), `lower.cpp:269-271` ("main"),
`lower-statics.cpp:305-309` (`append`), `lower.cpp:545-551` (`text`),
`lower-calls.cpp:714-718` (`append_name`), `objects.cpp:331-335`: each copies
a C string byte by byte into an owned array only so that
`ObjectUnit::define_function(const OwnedArray<char> &)` can read
`data()/size()`.  Smallest fix: make the `ObjectUnit` entry points take
`std::string_view`; the loops and their temporaries go (about 40 lines).

### [low] [CONFIRMED] the same "which variant, load tag, per-variant fields" walk four times
`lower-calls.cpp:509-556` (`equal_parts`), `:560-606` (`order_parts`),
`:609-651` (`clone_parts`), `:654-712` (`format_parts`) each repeat: load tag
if enum, loop variants, test tag against `variants[n].value`, loop fields.
Not wrong; a single "for each variant/field of the value at x" helper taking
the per-field action as a small enum would cut about 60 lines.  (A plain
loop helper, not a lambda, per the house rules.)

## ARCHITECTURE

Largest files and functions:

| File | Lines | | Function | Lines |
|---|---|---|---|---|
| `prelude.cpp` (Rust text in raw strings) | 1984 | | `FunctionLowering::intrinsic` (`lower-calls.cpp:313`) | 190 |
| `parse-items.cpp` | 1727 | | `TypeTable::spell` (`types.cpp:501`) | 169 |
| `check-expressions.cpp` | 1151 | | `Checker::check_kind` (`check-expressions.cpp`) | 165 |
| `check.cpp` | 1053 | | `Parser::format_arguments` (`parse-format.cpp`) | 128 |
| `traits.cpp` | 973 | | `Parser::known_item` (`parse-items.cpp`) | 123 |
| `parse-expressions.cpp` | 955 | | `Checker::check_pattern` (`check-patterns.cpp`) | 121 |
| `parse-macros.cpp` | 919 | | `Mangler::type` (`mangle.cpp`) | 113 |
| `syntax.h` | 835 | | `Program::evaluate` (`constant.cpp:340`) | 110 |

No god function; the big ones are flat switches.  `Program` (`program.h`,
401 lines, about 120 member functions spread over `program.cpp`,
`traits.cpp`, `constant.cpp`, `layout.cpp`, `objects.cpp`, `evaluate.cpp`,
`check.cpp:781`) is the one god class: conversion of syntax to types, trait
resolution, layout, folding, object-safety and the hand-off to the lowering.

### [high] [KNOWN design, consequences CONFIRMED] a body is checked per instance and the results live in the one syntax tree
`doc/PLAN-rust.md:37-38` states it ("like a C++ template").  Consequences
read in the code, each a place where another component has to know about it:
- `check.cpp:59-74`: `check_function` repeats `check_body` up to 8 times
  because a nested check of another instance of the same function
  (`Program::hidden_type`, `check.cpp:781-823`, which constructs a fresh
  `Checker` and checks right there) overwrote the tree; after 8 it refuses
  ("a function that returns this many types of itself").
- `lower.cpp:377-396`: `make` must lower the body and then its closures
  immediately ("now: the next instance's types replace those in the tree").
- `evaluate.cpp:99-104` and `lower-statics.cpp:473-476`: a function that is
  being lowered cannot be run at compile time for another instance
  (`is_being_made` → "not supported yet").
- `lower-statics.cpp:16-24` (`ready`), `evaluate.cpp:105`, `:496`,
  `lower-statics.cpp:458,464`: five places construct a second `Checker`
  because "the crate's is in use by the function being lowered".
- The tree also carries lowering state: `Local::slot`/`slot_of`
  (`syntax.h:401-402`), `Pattern::tried` (`:446`), `Function::is_being_made`,
  `Function::checked_for`, `Constant::is_lowering/is_written/symbol`, and
  `syntax.h` includes `codegen/gen.h` for it.
Harm: every new feature that looks at two instances at once needs another
special case; a generic function never instantiated is never checked
(KNOWN, plan line "A generic function that is never used is not checked");
cost is instances × body size × (up to 8).  Smallest structural fix: keep the
per-instance results in a side table owned by the `Checker` (indexed by a
dense expression/pattern/local number assigned at parse time) instead of in
the nodes; the tree becomes immutable after parsing and the five workarounds
above disappear.  That is a real refactor; the cheap interim step is to move
only the lowering state (`slot`, `tried`) out of the nodes.

### [medium] [CONFIRMED] facts the checker knows are guessed again by the lowering
- `lower-control.cpp:538`: `bool is_option = t->arguments.count == 1;` and
  `:540-544` hard-code "Option is `{None, Some}`, Result is `{Ok, Err}`",
  while the checker identified both by lang item (`check-expressions.cpp:
  868-871`).  `lower-control.cpp:440` (`variants[1][0]` is `Some`'s field)
  the same for `for`.
- `lower-arithmetic.cpp:336-339`: the comparison method is chosen as
  `1 + op - Operator::Less`, i.e. by the position of `lt/le/gt/ge` in the
  trait's source text; `:289` (`eq` is 0, `ne` is 1), `lower-calls.cpp:614`
  (`clone_trait->functions[0]`), `check-control.cpp:293,303`
  (`into_iter`, `next` are function 0).
Harm: silently wrong code if a `core` version orders a trait's methods
differently or adds one before them (the plan targets replacing the stand-in
by real core file by file).  Smallest fix: have the checker record the variant
(`Expression::variant`) and the callee (`helpers`) it already resolved by
name/lang item, and use `method_named` (exists, `traits.cpp:189`) once at
`Program` construction to store the method indices.

### [medium] [CONFIRMED] items found by plain name instead of lang item
`program.cpp:118-119`: `core_trait("IntoIterator")`, `core_trait("From")`
take the first trait of that name anywhere in core (`program.cpp:77-83`);
`:130-133` `library_item("Eq"/"Ord"/"Display"/"Iterator")`;
`lower.cpp:208` `is_named(f.name, "__open_panic")`; `compile.cpp:56-58`
modules `prelude` and `__library`; the lowering calls stand-in helpers by
string: `__panic_text`, `__index_out_of_bounds`, `__range_out_of_bounds`,
`__remainder`, `__debug_parts`, `__rotate_left` … (`lower-calls.cpp:353-365`,
`lower-arithmetic.cpp:36,163`, `lower-expressions.cpp:61,81,92`).
Legitimate: everything looked up through `lang_trait`/`lang_adt`
(`program.cpp:68-92`, `#[lang]`/`#[rustc_diagnostic_item]`), the `__Integer`…
marker traits of the stand-in, and the `cfg` keys in `parse-items.cpp`.
Partly KNOWN (`doc/PLAN-rust.md:317`: "three stay").  Harm: a user or core
trait named `From` declared earlier in core's module order is taken.  Fix:
`#[lang]`-style attributes on the stand-in's own items (it is our text), and
one table of the helper functions resolved once in `Program::Program`
instead of `prelude_function(name)` (intern + hash) at every panic site.

### [low] [CONFIRMED] layering: the Rust tree is built on the C++ front end's container and counted in its statistics
`syntax.h:18,28`: `#include "frontend/cplusplus/owned.h"`,
`using cplusplus::OwnedArray`; `Pool` calls `cplusplus::heap_malloc`
(`unit.cpp:35`), so Rust allocations are counted in
`cplusplus::heap_calls` (`-fcxx-sema2-statistics`).  The header is in
`src/include/`, so no internal header is included; but `owned.h` describes
itself as "the C++ front end's memory".  Fix: move `OwnedArray` to
`include/common/`.  Likewise `Unit::target` holds a `pp::Pp*` enum value
(`unit.h:158`, `object.cpp:13-24`) and `compile.h` includes `pp/pp.h` for a
language with no preprocessor.  No other front end's internal header is
included (checked every `#include` in the module).

### [low] [CONFIRMED] stale `AGENTS.md`
`AGENTS.md` does not mention `src/frontend/rust/`, `doc/PLAN-rust.md` or the
`suite-rust` tests at all, and describes vroom as "a fast C and C++
toolchain"; it names `frontend/cplusplus/lower/` where the tree has
`sema2/lower/` and `vir-build/`.

### [low] [CONFIRMED] dead/pointless code met
- `lower-calls.cpp:511-513`: `equal_parts` makes a slot, two labels and a
  store before the array early return at `:514-521`, which never uses them.
- `lower-expressions.cpp:649-650`: `Kind::CString` returns an empty value;
  unreachable because the checker refuses it (`check-expressions.cpp:1009`),
  a `VBUG` would say so.
- `Intrinsic::Nothing` and `None` share a fall-through (`lower-calls.cpp:
  498-501`).

## OWNERSHIP

### [high] [CONFIRMED] one syntax tree, several checkers and a lowering writing and reading it re-entrantly
(08-rust's fourth raw finding.)  See ARCHITECTURE 1 for the sites.  The
ownership problem specifically: while `FunctionLowering` walks a body
(`lower.cpp:398-420`) it can call `crate.promoted`/`constant_symbol`/
`associated_symbol` → `CrateLowering::run` (`evaluate.cpp:303`) → VIR's
interpreter → `make_now` (`evaluate.cpp:83`) → `Checker other; make(found,
other)`, which checks and lowers other functions, and through
`Program::hidden_type` (`check.cpp:803`) any further instance.  The only
guard against one of those being another instance of the function whose
annotations the outer lowering is still reading is `is_being_made`, tested in
`make_now` (`evaluate.cpp:99`) and in `run_checked` — there only AFTER
`with.check_function(own)` and `make_closures` have already rewritten the tree
(`lower-statics.cpp:458-476`); `hidden_type` has no such test.  In the
`run_checked` case an error is reported, so the compile fails, but the outer
`FunctionLowering` then continues over a tree annotated for a different
instance (types of other sizes in `layout.variants[0][e->field]`,
`lower-expressions.cpp:129`) before the error count is looked at.
Severity high for the design, low for today's reach (needs a generic
function whose instance's associated constant runs another instance of it).
Smallest fix now: test `is_being_made` before the check in `run_checked`
and in `hidden_type`.  SUSPECTED for an actual crash: settle with a test
where `impl<T> Tr for S<T> { const N: usize = f::<u8>(); }` is used inside
`f::<u16>`.

### [medium] [CONFIRMED] `Program` state saved and restored by hand in three different ways
`Program::scope`, `projections`, `depth`, `uses_parameter`, `matching`:
`evaluate.cpp:403-429` (`Suspended`, RAII: scope, projections, depth,
uses_parameter), `check.cpp:806-819` (by hand: scope, projections, depth,
matching — not `uses_parameter`), `traits.cpp:683-711` (mark/undo of types,
`projections.resize`, `names_missing`), `constant.cpp:474-478` (scope only),
`lower-expressions.cpp:176-184` (`shared_base/shared_data`),
`lower-statics.cpp:95-100` (`out.is_run/may_fail`).  Harm: the sets differ,
so a nested check from `hidden_type` leaves `uses_parameter` of the inner
check visible to the outer `constant_of` (`constant.cpp:571-577`).  Fix: use
`Suspended` at `check.cpp:806` too (it is already the right set plus one),
delete the hand copy.

### [medium] [CONFIRMED, KNOWN in part] nested builds under `vir::ContextScope`
Sites: `evaluate.cpp:85` (`make_now`), `:313` (`run`), `objects.cpp:330`
(`callable_symbol`), `lower-statics.cpp:467,470` (`run_checked`).  What
happens inside a scope: building only (`FunctionBuilder`, `b.finish()`),
`vir::function_save` (`evaluate.cpp:324`) and
`PrebuiltFunctions::add` via `object.function_body` — no VIR pass, no
register allocation, nothing that uses the pass/allocator thread-locals.  The
interpreter itself (`vir::run_program`, `evaluate.cpp:336`) runs OUTSIDE the
inner scope, in the context of the half-built outer function; I found no
`context_get` in `vir/interpret.cpp`, so that is safe as read.  So the VIR
review's worry does not materialise for Rust today.  Two real problems:
(a) KNOWN (`doc/PLAN-rust.md`: "`vir::ContextScope` is not restored when
`job_fail` leaves it by `longjmp`"); in a long-lived process (`vpp --batch`,
vbuild) the thread then keeps building in an inner context.  (b) Two nested
builds are NOT under a scope: `lower.cpp:273-286` (`lower_main`) and the
main loop's `lower_body` are top level and fine, but
`CrateLowering::make_closures(with)` at `lower.cpp:391` and `closure_symbol`
are only top level by convention; anything that reaches `lower_body` from
inside a `FunctionLowering` without passing `make_now`/`run_checked` would
build in the outer context.  I found no such path (`function_symbol` and
`closure_symbol` only queue).  SUSPECTED-safe; an assertion in `lower_body`
that no builder is open on this context would pin it.

### [low] [CONFIRMED] `Program::lowering` dangles after lowering
`lower.h:50` stores `this` in `program.lowering`; `compile.cpp:95` creates
the `CrateLowering` as a temporary.  After the statement `program.lowering`
points at a dead object; nothing uses `program` afterwards today.  Fix: clear
it in `~CrateLowering`.

### [low] [CONFIRMED] `owned` is a one-shot flag passed through a member
`lower-control.cpp:36-40` sets `owned = e`, `lower-expressions.cpp:583-584`
consumes it; the early return at `:581-582` (terminated block) leaves it set
for the next expression.  Harmless today (pointer identity), fragile; pass it
as a parameter.

### State between crates/units in one process
None found: no `static` or `thread_local` data in the module (grep), `Unit`,
`Program`, `CrateLowering` are locals of `rust::compile` (`compile.cpp:78-
106`).  What survives a compile is only outside the module: the thread's
`vir::Context` chain (MEMORY 4) and whatever `cc::ast_builder_open/close`
keep.

## PERF

### [high] [CONFIRMED] trait resolution, signatures and type conversion are never memoised
(08-rust's first raw finding; n and call sites added.)
- `traits.cpp:741-779` `find_impl`: walks every impl of the trait
  (`first_impl` list).  Per impl `match_impl` (`:658-713`): one fresh unknown
  `Type` per impl generic (`:676-678`), the impl's self type converted from
  syntax again unless the impl has no generics (`self_of`, `:624-632`), the
  trait path resolved by name again (`convert_trait`, `:689-691` →
  `Unit::trait_of_path` → `Unit::resolve`), then every bound of the impl
  (`fails`, `:952-971`) recursively through `satisfies` → `find_impl`.  The
  only filter is the outermost syntactic kind (`may_be_for`, `:635-656`), so
  all impls for path types (`impl PartialEq for u8`, `… for u16`, …) are
  converted and unified one by one.  Bounded only by `depth > 100` and 65,536
  matches per outermost query (`:662-674`; the plan notes "rustc remembers
  the answers and goes on").
- `program.cpp:630-664` `implementation_of`: a `find_impl` per call, and it
  is called for every lowered call of a trait method BEFORE the symbol cache
  is looked at (`lower.cpp:179-182`), again in `call_callable`
  (`lower-calls.cpp:163`), `table_symbol` (`objects.cpp:310`),
  `constant_of`/`evaluate_associated` (`lower-expressions.cpp:252,262`).
- `program.cpp:596-608` `signature_of`: converts every parameter type from
  syntax and allocates a new list on every call; `environment_of` (`:573-594`)
  under it re-converts the impl's self type and trait path.  30+ call sites,
  several per call expression (`lower-calls.cpp:96,224,275,287`,
  `objects.cpp:436,438` twice in a row, `check-calls.cpp:56,461,635`).
- `layout.cpp:46-53` `field_type`: converts a field's type from syntax on
  every field access, pattern and layout query.
- `check-calls.cpp:500-557` `find_method`: per autoderef step up to ten
  passes (`find_own`/`find_of_trait` × by value, by `&`, by `&mut`) over the
  chain of ALL functions in the unit with that name
  (`NameEntry::first_method`, `:144,171,194`); each candidate costs a
  `match_self` (= `match_impl`) or a `satisfies` (= `find_impl`).
- `traits.cpp:608-620` `associated_type(Type*, Name)`: loops over every trait
  of the unit calling `satisfies`.
- `check.cpp:824-881` `settle`: up to 100 rounds, each re-running
  `satisfies` + `fails` for every open instance; called from `settled()`
  wherever a type is needed.
n in practice: with the stand-in, tens of impls per trait and a handful of
functions per name, so it does not show.  With `core` 1.49 (the plan's
goal): `fmt` ≈ 300 functions, `from`/`eq`/`clone` ≈ 100-200, `PartialEq`,
`From`, `Add` ≈ 50-150 impls each — one `x.fmt(f)` or `a == b` on a
non-primitive is then (10 passes) × (hundreds of candidates) × (impl list ×
bounds), repeated per instance and up to 8 times per check.
Smallest fixes, in order of payoff: (1) memoise `implementation_of` on the
interned `Definition` type (one pointer field; valid when the type has no
unknowns); (2) memoise `signature_of`/`lowered_signature` the same way;
(3) cache `Path → Trait*` on the `Path` node (`names.cpp:200`; the plan
says a path means the same wherever it is instantiated); (4) bucket a
trait's impls by the head of their self type (adt pointer / primitive kind)
so `find_impl` tries only plausible ones; (5) a `(TraitRef) → FoundImpl`
table for fully known refs.

### [medium] [CONFIRMED] core is lexed, parsed and name-collected again for every crate
`compile.cpp:49-51`: `prelude_source(has_core)` is parsed by `parse_crate`
into `unit.core` at the start of every `rust::compile`; with `--sysroot`
that is the stand-in plus the files of rustc's `core` it reads as modules
(`doc/PLAN-rust.md:13-18`).  Nothing is kept between units of one process.
n = size of core: 2k lines today, up to 85k lines (≈ 0.7 M tokens of 80
bytes) per `hello.rs` at the goal.  This is the same problem the C++ side
solves with prefix snapshots; the smallest step is to keep the parsed core
`Unit` prefix per thread and fork the name tables, which needs the tree to
be immutable after parsing (ARCHITECTURE 1).

### [medium] [CONFIRMED] linear scans in per-query paths
- `names.cpp:211-223` `is_trait_in_scope`: walks every name of the enclosing
  module(s) and of the std prelude, without early exit, for each trait
  candidate of each method lookup (`check-calls.cpp:203` via
  `Program::is_in_scope`, `traits.cpp:213-234`, which also re-resolves every
  bound path of the environment).  n = names in a module (hundreds in core's
  root).  Fix: a per-module set of imported traits built once by the
  collector.
- `types.h:308`, `types.cpp:140`: the type table has a fixed 1024 buckets;
  every function instance, closure type and structural type is a `Type` in
  it, so chains grow linearly past a few thousand types.  Fix: grow it as
  `Unit::grow_definitions` does for names.
- `evaluate.cpp:86-108` `make_now`: for every function the interpreter asks
  for, scan `pending` and `pending_closures` by symbol and shift the tail
  down; `:288-290` `size_of_data` scans every constant of the unit.  n =
  pending instances (hundreds); only on the const-eval path.
- `objects.cpp:292-294` `tables` and `evaluate.cpp:175-178` `interned`:
  linear by design, small n.
- `names.cpp:146-163`, `program.cpp:256`, `traits.cpp:504`: `is_named(x,
  "crate"/"self"/"super"/"Self")` does `strlen` + `memcmp` on every path
  resolution although keywords are already interned by `intern_keywords`;
  compare `Name` ids.

### [low] [CONFIRMED] generated-code quality visible by reading
- Every scalar local, temporary boolean and loop counter is a stack slot
  with loads and stores (`lower.cpp:432-493`, `lower-control.cpp:340-345`,
  `lower-expressions.cpp:672-682`); this relies on VIR's slot promotion,
  which is fine at `-O1+` and is the `-O0` cost.
- `[v; n]` (`lower-expressions.cpp:392-423`) is a byte-offset loop storing
  one element at a time except for an all-zero scalar; a non-zero byte fill
  could use `b.fill`.
- Each panic site materialises its own message and `file:line:col` string
  (`lower-arithmetic.cpp:20-40`); whether `ast_builder_string_data` merges
  equal messages I did not check (SUSPECTED object-size cost only).
- Comparing aggregates always calls the `PartialEq` method through memory
  (`lower-arithmetic.cpp:270-290`), also for tuples of scalars.

## MEMORY

### [high] [CONFIRMED] the unit's `Pool` is the scratch memory of every query
(08-rust's second raw finding.)  `Pool` (`syntax.h:70-109`, `unit.cpp:19-
47`) is freed only when the `Unit` dies, and these per-query temporaries are
allocated from it:
- `TypeTable::unknown` (`types.cpp:271-273`): a whole `Type` (≈ 190 bytes,
  see below) per inference variable; `match_impl` makes one per impl generic
  on every attempt, successful or not (`traits.cpp:676-678`), `instance_of`
  one per function generic per call (`check-calls.cpp:43`).  `undo` only
  unbinds them.
- Argument lists: `complete` (`traits.cpp:63-79`) behind `standard_ref`/
  `open_ref`/`convert_trait`, `with_self` (`:781-788`), `match_impl` result
  (`:705`), `found_since` (`types.cpp:379-384`), `principal_of` and
  `object_types` (`objects.cpp:48-57,98-105`; `type_owner` calls
  `object_types` just to scan it), `signature_of` and `closure_signature`
  (`program.cpp:602,626`), `call_callable` (`lower-calls.cpp:143,161`).
- Per check of an instance: `with_parameters` (`program.cpp:510-571`) makes
  a `TypeParameter` + `Type` per generic and a `GenericScope`;
  `open_scope` (`:456-464`); `kept(Environment)` (`:437-442`); one `Local`
  per binding pattern (`check-patterns.cpp:166`, `check-control.cpp:93`) —
  all again for each of the up-to-8 rechecks and each instance.
- `evaluate_whole` (`evaluate.cpp:490`) makes a `Constant` per array length
  or discriminant that needs a run.
So memory grows with (queries made), not with (program size).  Smallest fix:
give `Program` a second `Pool` for scratch with mark/release around
`Checker::check_body`, `match_impl` and the lowering of one function, and
keep only what is interned (hash-consed types, lists hanging off them,
layouts) in the unit's pool.  Unknowns need a 16-byte variable record, not a
full `Type`.

### [medium] [CONFIRMED] record sizes
(08-rust's third raw finding, recounted from the declarations; x86-64/arm64,
`Bits` = 128-bit so 16-byte alignment.)
- `Token` (`syntax.h:225-235`): kind, fragment, `Location` (8), length,
  name, suffix, `Bits` (16), double, `List` (16) = 80 bytes for every token
  including punctuation; expansion output is tokens too (the plan's "4
  million tokens … 1 to 2 GB").  A 16-byte token with the literal payload
  in a side array is the obvious shape (`frontend/lex/` tokens are that
  size).
- `Expression` (`syntax.h:527-633`): about 55 fields, ≈ 370-384 bytes, for
  every literal and path; the syntax part is ≈ 220 bytes and the "result"
  part (type, adjustment, steps, adjusted, local, constant, variant, callee,
  two helpers, loop, closure_types, 12 flags) ≈ 150 bytes that only matter
  per instance.
- `Type` (`types.h:106-225`): ≈ 190 bytes (kind and flags, parts, length,
  element, arguments, adt, function, trait, found, serial, parameter,
  closure, hash link, layout, two `optional<bool>`, symbol, value_symbol,
  value, asked_by, hidden, bounds_in) — one record shape for primitives,
  inference variables, function instances and closures.
- `Pattern` ≈ 176 bytes (two `Bits` for `low/high` on every pattern,
  including wildcards and bindings); `Definitions` (`unit.h:47-87`) ≈ 150
  bytes per (module, name); `Local` ≈ 56.
Severity medium because every node is also multiplied by MEMORY 1.

### [medium] [KNOWN] a static's and a constant's whole image is built in the compiler
`lower-statics.cpp:311-316,554` (`resize_to_zeros` to the layout's size,
capped only by `largest_size = 2^40`, `layout.cpp:28`), and
`ObjectUnit::end_data` scans it byte by byte for zero (`object.cpp:143-
145`).  `static BIG: [u8; 1 << 32] = [0; 1 << 32];` allocates and scans
4 GB.  Plan: "A static's whole image is allocated in the compiler, however
large."

### [medium] [SUSPECTED] a full `vir::Context` per nesting level, kept for the thread
`vir/vir.cpp:90-99`: the first `ContextScope` inside a context creates a
second `vir::Context` (all the `vreserve`s of `VIR_MAX_INS` etc.) and keeps
it in `outer->inner`.  Rust nests scopes: `run` (`evaluate.cpp:313`) inside a
function being lowered, `make_now` (`:85`) inside the interpreter of that
run, a promoted constant of the function made there → `run` again, and
`run_associated` allows 64 levels (`lower-statics.cpp:488`).  Each level is
another full reservation that lives as long as the thread.  Reservations are
address space, not memory, until touched; what would settle the size: the
sum of the `vreserve`s in `vir.cpp:42-86` × the deepest nesting a test
reaches.  Relevant to the "reservations at most clang's" goal in
`vpp --batch`/vbuild threads.

### [low] [CONFIRMED] deep native recursion without a stack guard on the lowering/const-eval side
The parser and checker bound nesting (`parser.h:279-283`, `check-
expressions.cpp:969`, `check-control.cpp:147`: depth 1000 or
`port::stack_guard_low()`), so `FunctionLowering::evaluate` recursion is
bounded by what they accepted — but its frames are larger and it can start
deep inside the interpreter.  What the Rust side adds to the interpreter's
own limits: 20,000,000 steps (`evaluate.cpp:327`), 1000 levels in `keep`
(`:206`), 64 nested associated-constant runs (`lower-statics.cpp:488`), 128
self-instantiations and 65,536 type parts (`lower.cpp:207`).  It adds
nothing for native stack: each `vir::run_program` is a new machine whose
2000-call limit restarts, and between two machines sit `make_now` → `make` →
`check_function` → `lower_body` → `promoted` → `run`.  Worst case is
(nested runs) × (2000 interpreter frames + a checker and a lowering
recursion each).  No `stack_guard_low` in `evaluate.cpp`, `lower*.cpp`,
`layout.cpp` (`layout_of` recurses to depth 400, `layout.cpp:278`) or
`TypeTable::unify/resolve/erase`.  Smallest fix: one
`port::stack_guard_low()` test in `CrateLowering::run` and `make_now` that
turns into "constant evaluation is nested too deep".  SUSPECTED as an
overflow: settle with a const fn recursing 1900 deep that at the bottom
names an associated constant doing the same.

### [low] [KNOWN/CONFIRMED] symbol names without back references
`mangle.cpp:1-5` (stated).  With `most_parts = 65,536` type parts allowed
per instance (`lower.cpp:207`) a single v0 name can reach megabytes, built
in an `OwnedArray<char>` per `function_symbol` call.

## BUGS

(Not hunted; met while reading.)

### [low] [CONFIRMED] E0512 (transmute size mismatch) is reported at the intrinsic's declaration
`lower-calls.cpp:387-391`: `unit.error(definition->function->at, …)` — the
location of `transmute` in core, not of the call; and because `Unit::report`
deduplicates by (location, code) (`unit.cpp:242-246`), a second bad
transmute in the crate is not reported at all.  The lowering of an intrinsic
has no call location; pass `e->at` down (`shift` at `:343-347` has the same
wrong `definition->function->at` for its overflow panic text).

### [low] [CONFIRMED] "array type is too big" is reported at location 0
`layout.cpp:196`: `unit.error({}, "E0080", …)` prints the first byte of
core's text as the place.

### [low] [CONFIRMED] errors without a code are never deduplicated
`unit.cpp:242-248`: only coded errors are remembered, so every
`unsupported()` (code null) is printed once per instance and per recheck of
the function (up to 8 × instances), eating the 50-error budget (`:234`).

### [low] [SUSPECTED] `find_of_trait` ambiguity flag
`check-calls.cpp:207`: `is_ambiguous = chosen;` is assigned for every
candidate that passes, so with candidates A, B the flag is set, correct; but
a candidate that is the same trait method reached twice (two `Function`
records of one name in one trait cannot happen) is fine.  The real question
is the ones skipped as out of scope before: `out_of_scope` is overwritten by
the last one only.  Cosmetic (diagnostic text).

### [low] [SUSPECTED] host-endian read of interpreter results
`evaluate.cpp:111-116` `number_at` does `memcpy` into a `uint64_t`;
`write_bytes` (`lower-statics.cpp:45-51`) and `number_of`
(`evaluate.cpp:358-365`) are explicitly little-endian.  Wrong on a
big-endian host only; `raw-object.h` says both targets are little-endian,
nothing says the host is.

### Refusals versus silently wrong
Reading found the module on the right side of this: values with destructors
that move, trait-object drops, float range patterns, C strings, deep guards,
unsized struct tails are all `unsupported` errors.  The documented
exceptions are in the plan ("Not checked: moves and borrows", a never-used
generic function is not checked, constants rustc refuses are accepted).  The
one place where reading suggests silently wrong rather than refused is
ARCHITECTURE 2 (variant and method positions assumed).
