# Review 2026-12-24, track RUST (src/frontend/rust, PR #1620 claude/rust-alloc)

Read-only review. Paths are relative to `src/frontend/rust/` in the worktree
`.claude/worktrees/review-2026-12-24` (origin/main c08a8e4ac0) unless they start with `src/`.
The tree there is 25,740 lines (not 36,000); `prelude.cpp` is 1,984 lines (not 3,900).
doc/PLAN-rust.md calls this "a hobby project in the spirit of gccrs, not part of any release gate";
severities below are relative to that.

## Answers to the track's questions (short)

- **Phases and owners.** `lexer.cpp` (own scalar lexer) -> `parse-*.cpp` (syntax tree in `Unit::pool`;
  `macro_rules!` matched and transcribed on tokens, no re-lexing) -> `names.cpp` (`Collector`: module
  tree, `use`, impl->trait) -> then, per *instance* of each used function: `Checker` (type inference,
  trait solving through `Program`/`traits.cpp`, results written into the syntax nodes) immediately
  followed by `FunctionLowering` (VIR). There is no separate "monomorphization" phase: `CrateLowering`
  keeps a work list of `Type::Kind::Definition` instances (`pending`), each checked and lowered once
  (deduplicated by the hash-consed `Type`'s `symbol`). A generic body is never checked without
  arguments (C++-template style), though `T` is opaque while it is checked.
- **VIR.** It lowers straight to VIR through the shared `codegen::gen::FunctionBuilder`
  (`src/include/codegen/gen.h`, the same one `frontend/cplusplus/sema2/lower` uses), uses the shared
  `PassingRules` for aggregate ABI classification (it only flattens its own types into
  `gen::Field`s, `lower.cpp:82`), the shared `gen::Runtime` helpers, and hands functions and data to
  the code generator through `frontend/c/ast-builder.h` (`object.cpp`). No own builder, no own ABI rules.
- **Own copies of shared things**: arena (`Pool`, KNOWN), diagnostics printer (`Unit::report`, KNOWN),
  a small constant folder (`constant.cpp`, KNOWN; it does use `common/constant-arithmetic.h`),
  128-bit integer lowering (RS-D1), layout (`layout.cpp`, Rust-specific, justified), v0 mangler
  (`mangle.cpp`, Rust-specific, justified), a type table and a definitions hash table (hand-rolled),
  a lexer. Reused: `common::StringIndex` for interning, `common::UInt128`, `cplusplus::OwnedArray`,
  `port::stack_guard_low`, `port/file.h`.
- **prelude.cpp**: Rust source in raw string literals (13 parts joined by `consteval`): std's
  macros as `macro_rules!`, a stand-in `core` in a hidden module `__library` (numbers, Option/Result,
  iterators, fmt), and facades. With `--sysroot` a second assembly (`core_modules`, line 1862) lists
  37 of core 1.49's files by name, six by `#[path]`. The compiler itself finds library items by
  `#[lang]`/`#[rustc_diagnostic_item]` (program.cpp:95-136); name-based exceptions are few
  (RS-A4). `format_args!`, `concat!`, `stringify!`, `cfg!` are parser built-ins as in rustc; derives
  are intrinsics that walk fields (`Intrinsic::EqualParts` ...), not generated source.
- **Constants in the interpreter**: see RS-A2, RS-P3, RS-M3. Named and associated constants are
  cached; anonymous ones (array lengths, const-generic arguments) are not.
- **House rules**: no ternaries, no `thread_local`, no mutable globals, one comparator lambda for
  `std::sort` (exhaustive.cpp:218), std headers `<array> <algorithm> <bit> <limits> <optional>
  <string_view> <utility>` only. Raw pointers (`Type *`, `Function *`) rather than typed index
  handles, which is at least not the raw-index pattern. One TU per file (`vcc_module(rust ...)`), no
  VPRIV/unity.
- **Soundness**: moves and borrows are not checked and the program is compiled anyway (KNOWN,
  stated first in the plan). Exhaustiveness is checked (`exhaustive.cpp`), coherence partly
  (`check_coherence`, overlap without the orphan-future rule, KNOWN). Core items the parser cannot
  handle are dropped silently (RS-A5, KNOWN).

## Findings

### 1. DUPLICATION

**RS-D1 (medium) 128-bit integer arithmetic by words, third copy.** dd2d10a352.
`lower-wide.cpp:18-269` (word load/store, compare, add/sub with carry and overflow, multiply, convert,
bit counts) against `src/frontend/cplusplus/sema2/lower/wide.cpp` (680 lines, `wide_word`,
`wide_compare`, `wide_operation`, `wide_convert`) and `src/frontend/cplusplus/vir-build/wide.cpp`
(990 lines). The commit message says "as in the C++ front end". The shared builder already owns
`FunctionBuilder::Words`, `shift_words` and `multiply_high` (`src/include/codegen/gen.h:469-474,643`),
so the place exists. Harm: three places to fix a carry or sign bug; the Rust copy adds overflow
flags the others lack. Fix: `Words add_words/sub_words/compare_words/multiply_words` (with an
optional overflow value) in `FunctionBuilder`, used by all three. CONFIRMED by reading (the C++
bodies were compared by function list, not line by line).

**RS-D2 (low) Save/restore of the checker's context written four times, each a different subset.**
73c58b26c3, cfe858c0ae, d2b60cced3. `Program::Suspended` (evaluate.cpp:403-429: scope, projections,
depth, uses_parameter), `Program::hidden_type` (check.cpp:807-820: scope, projections, depth,
matching, by hand), `Program::evaluate_associated` (constant.cpp:474-478: scope only),
`Program::projected` (traits.cpp:473-478: scope only). See RS-O2 for the harm. Fix: one RAII
class that saves all of it. CONFIRMED.

**RS-D3 (low) KNOWN: own arena, own diagnostics, second constant folder.** 95ae9d7b6c.
`Pool` (unit.cpp:20-58, malloc chunks) beside `common/region.h`; `Unit::report` (unit.cpp:231-270,
`dprintf`) beside `diag/` (so `-fdiagnostics-format=json`, SARIF, vccd's diagnostics store get
nothing); `constant.cpp` beside `common/constant-arithmetic.h`. All three are listed at the end of
doc/PLAN-rust.md "Known gaps". Not repeated below.

**RS-D4 (low) Literal text copied char by char into `OwnedArray<char>` in six places.**
`lower.cpp:171-173, 191-193, 270-271, 547-549`, `lower-statics.cpp` (static_symbol name loop),
`types.cpp:461-471`. A `append_text(OwnedArray<char>&, std::string_view)` helper would cut them.
CONFIRMED, cosmetic.

### 2. ARCHITECTURE

**RS-A1 (high) The checker's results live in the syntax tree and are overwritten per instance; a
ring of flags and retries keeps that safe.** 95ae9d7b6c, 62be2b241f, cfe858c0ae, 73c58b26c3.
`syntax.h:1-9` states the design; `Expression` (syntax.h:497-590) carries `type, adjusted, callee,
helpers, steps, local, constant, variant, field, peeled, borrows...`, `Pattern` and `Local` likewise,
and `Local::slot/slot_of` (syntax.h:377-379) is even the *lowering's* frame slot. Consequences found
in the current code:
- every instance of a generic function is re-checked from scratch (inference, method lookup, trait
  solving), then lowered at once because the next check destroys the annotations
  (`lower.cpp:390` "now: the next instance's types replace those in the tree");
- `Checker::check_function` (check.cpp:59-74) loops up to 8 times because a nested check of another
  instance of the same function (through `Program::hidden_type`, check.cpp:813) may have overwritten
  the tree under the running check; past 8: "a function that returns this many types of itself";
- `Function::is_being_made` + `make_now` (evaluate.cpp:99-104) refuse "a function run at compile
  time for its own body", and `run_checked` refuses "a constant run for its own body"
  (lower-statics.cpp ~477): valid programs are rejected because two instances cannot be alive at once;
- `Environment::is_stale` (program.h:30, constant.cpp:91,411,416,476) tells the constant folder not
  to trust annotations that belong to another instance;
- `pending_closures` vs `make_closures` (lower.cpp:352-375): closures must be lowered right after
  their function, except those of constants "whose trees keep what was found".
Harm: compile time scales with instances x body size for checking, not only lowering; correctness
depends on every reentrant path knowing the protocol (SUSPECTED hole: between a nested overwrite and
the `checked_for` test the outer check keeps reading `e->type` of already-visited nodes that now
belong to the other instance; if that produces an error `check_body` returns false before the retry,
check.cpp:68-71. A recursive `-> impl Trait` function called with two argument sets would settle it).
Smallest fix that keeps the design: allocate the result records per check (an array indexed by a
node number, owned by the `Checker`), so two instances can coexist; that removes `is_stale`,
`checked_for`, `is_being_made` and the two refusals. The real fix is checking a generic body once
against its bounds (the `TypeParameter` machinery of 62be2b241f already does the hard half) and
lowering by substitution. CONFIRMED by reading (the design and the guards); the hole is SUSPECTED.

**RS-A2 (medium) Checking and lowering are mutually recursive through constant evaluation.**
73c58b26c3, 259c21d7e3. `Program::lowering` (program.h:281) is a back pointer from the type/trait
layer to `CrateLowering`. Path: `Checker` -> `Program::convert` (array type) -> `constant_of` ->
`evaluate_whole` (evaluate.cpp:482) -> new `Checker` + `CrateLowering::run_scalar` -> builds a VIR
function -> `vir::run_program` -> host callback `run_function` -> `make_now` -> new `Checker` +
`make` (check and lower a whole other function, emitting it into the object) -> which may convert
another array type ... The depth is bounded by `run_depth` 64 only for associated constants
(lower-statics.cpp:488); the `evaluate_whole` -> `make_now` chain has no counter of its own and
relies on `is_being_made` and the native stack. Harm: a type conversion anywhere (also inside
`match_impl`, inside `layout_of`) can emit functions into the object and run 20M interpreter steps;
errors of the called function are reported in the middle of an unrelated check; the layering
"program.h: what the checker and the lowering both ask" is no longer true. Fix: evaluate type-level
constants in a pass before bodies are checked (item signatures and field types first), keyed and
cached (RS-P3), with the lowering reached through an interface owned by the evaluator rather than
`Program`. CONFIRMED.

**RS-A3 (medium) `Program::depth` is one counter for six unrelated recursions with different
limits, and hitting a limit is often a silent "no".** b30d339f6d, d2b60cced3.
`convert` limit 200 with an error (program.cpp:339); `extends` 100, returns false (program.cpp:142);
`declaring` 100, returns none (traits.cpp:245); `collect_bounds` 100, skips (traits.cpp:265,295);
`match_impl` 100, "does not match" (traits.cpp:662); `evaluate`/`stated_type`/`overflowing` 200,
"not constant" (constant.cpp:95,286,346). Because they share the counter, a trait question asked
while `convert` is 101-200 levels into a type gets "no impl / not a supertrait" without any
diagnostic about depth, which then surfaces as E0277/E0599 on valid code or picks a different impl.
Fix: one counter per recursion, and report the limit where it is hit (as `match_impl` does for its
65,536-step limit). CONFIRMED by reading; no program was constructed.

**RS-A4 (low) Remaining name-based knowledge of the library.** 95ae9d7b6c, 8b554423e7.
After R3 most items are found by lang item, but: `library_item("Eq"|"Ord"|"Display"|"Iterator")`
(program.cpp:129-132, KNOWN: 1.49 has no lang name), `core_trait("IntoIterator"|"From")` by bare
name over all of core's traits (program.cpp:77-83,114-115: the first trait of that name in any core
module wins), `__open_panic` by name (lower.cpp:208), `call_prelude("__range_out_of_bounds" |
"__index_out_of_bounds" | "__remainder" | "__panic_text" | "__debug_parts")`, the eleven `__X`
marker traits (program.cpp:30-42), and prelude.cpp:1862-1921 enumerating core 1.49's file names and
`#[path]`s. All are about the compiler's own support library, so this is the "compiler <-> its
runtime" contract rather than project hard-coding, but the 1.49 file list means another core
version needs a new list. Fix: give the stand-in items `#[lang = "..."]` of their own and read
core's real `lib.rs`. CONFIRMED.

**RS-A5 (medium, KNOWN) Items of core that do not parse are dropped silently, and an impl of core
that names something dropped is "off for the rest of the compile".** c5279c01f3.
`Parser::begin_item/end_item` (parse-items.cpp:1488-1520, `may_be_refused = scope->in_core`),
`Impl::names_missing` (traits.cpp:663,699-701; program.cpp:373-376). A dropped impl member leaves
the trait's default method in its place: a silent behaviour change, not an error. Listed in the
plan ("No program is known that shows either"). Also relevant: the `--sysroot` mode, which is where
this happens, is not run in CI (src/tests.cmake:309-318, "registered where they exist"), so most of
yesterday's core-driven code has no gate. Fix: a `-frust-dump=dropped` style developer listing and a
count checked by the rust-core suites. CONFIRMED.

**RS-A6 (low) `in_core` relaxations that accept invalid user code.** check.cpp:566-567: a
non-`const` function called in a constant is E0015 only if neither the callee nor the caller is in
core, so a user constant may call any non-const function of core (rustc: E0015). check.cpp:21: no
`unsafe` needed inside core (fine). parse-items.cpp:1410: `default fn` only in core (fine).
CONFIRMED by reading.

### 3. OWNERSHIP

**RS-O1 (medium) Syntax nodes are mutated by three owners.** Same commits as RS-A1.
Parser creates them; `Checker` writes result fields; `FunctionLowering` writes `Local::slot/slot_of`
(lower-patterns.cpp `local_slot`, lower.cpp:649-650) and `Pattern::tried` (lower-control.cpp:247);
`CrateLowering` writes `Function::is_being_made`, `Constant::is_lowering/is_written/symbol`;
`Program` writes `Constant::bits/evaluation`, `Alias::converting`, `Adt::tag/is_numbered`,
`Impl::type/trait_arguments/names_missing`. Likewise `Type` (types.h:383-455) carries the
lowering's `symbol`, `value_symbol`, `asked_by`, the layout, and the checker's `hidden`. None of it
is reset on an error path except by the owner's own unwinding (`Alias::converting`, `is_laying_out`
are reset; `Impl::names_missing` is sticky by design). Harm today is limited because a `Unit` lives
for one compile; it is what makes RS-A1 hard to undo. CONFIRMED.

**RS-O2 (medium) `Program` holds per-check state that reentrant callers must save by hand.**
`scope` (raw pointer to a pool `GenericScope`), `projections`, `depth`, `matching`, `matches_made`,
`uses_parameter`, `names_missing`, `has_overflowed`, `revealing` (program.h:183,336-339,391-397).
The four save/restore sites (RS-D2) differ: `Suspended` does not reset `matching`, so a constant
run started from inside `match_impl` (an impl's self type with a computed array length) checks its
expression with `matching != 0`, where an unknown type name in core is recorded as
`names_missing` instead of reported (program.cpp:373); `hidden_type` does not save
`uses_parameter`. `Checker::erase` ends with `program.scope = nullptr` (check.cpp:962) and
`with_parameters` begins with it (program.cpp:512): whoever checks last wins. Fix: move this state
into a `CheckContext` owned by the `Checker` and passed down, or one RAII guard. CONFIRMED by
reading; the `matching` case is SUSPECTED (needs a core impl with a computed length whose
evaluation names a missing type).

**RS-O3 (low) On `job_fail` (longjmp) the whole unit leaks, and VIR's context stack is left
switched.** `Unit`, `Pool`, every `OwnedArray` and `cc::ast_builder_close` (compile.cpp:95-106) are
skipped; memory is `malloc`'s (`cplusplus::heap_malloc`). Triggers inside the front end: `VBUG`
(lower.cpp:134, 283; evaluate.cpp:323), `VCHECK`, `out_of_memory`, and anything the code generator
fails on. `vir::ContextScope` not restored is KNOWN (plan). In vccd or `vpp --batch` this is a leak
per failed Rust job and, for the context, a later job on that thread building in an inner context.
The C++ front end has the same malloc ownership, so this is the house pattern; the Rust-specific
part is the context. CONFIRMED by reading.

**RS-O4 (low) `SourceText` copies: a file is read by `port::file_read`, copied into the pool, the
first buffer freed (unit.cpp:140-150).** Two copies transiently, no mmap. With `--sysroot` that is
all of the listed core files (several MB). CONFIRMED, minor.

### 4. PERF

**RS-P1 (high) Method lookup walks every function of that name in the crate and core, several
times per call, solving a trait question for each.** 95ae9d7b6c, ca820c46f9, 62be2b241f.
`Checker::find_method` (check-calls.cpp, loop over autoderef steps) calls `find_own` /
`find_of_trait` up to 10 times per step (by value, by `&`, by `&mut`, own then trait, plus the two
`reference(t)` probes). Each walks `NameEntry::first_method` (the chain of *all* methods and
associated functions called `name`, unit.h:117, names.cpp:300-305) and for each entry runs
`match_self` -> `match_impl` (fresh unknown per impl generic, `convert` of the impl's self type
unless it is non-generic and cached, unify, then `fails` -> `bound_holds` -> `satisfies` for every
bound) or `satisfies(open_ref(trait))` -> `find_impl` over all impls of that trait
(traits.cpp:741-779). Nothing is memoized: not (type, name) -> method, not (trait, type) -> impl,
not `is_copy(t)`, not `implementation_of` (called again by the lowering for every call,
lower.cpp:179). The chain holds inherent methods and trait declarations (names.cpp:353-358,
619-624), so n is modest (about 12 for every method `int_impl!` generates, 9 traits declare `fmt`),
but each trait candidate costs m = impls of that trait, and with `--sysroot` `Debug`, `From`,
`PartialEq`, `Clone` have hundreds (macro-generated per number type).
So one `x.fmt(f)` or `a == b`
on a non-primitive costs about 10 x n x (bounds x m) impl matches, and that again for every
instance of the enclosing generic (RS-A1). The plan already records two blow-ups fixed by caps
("a literal 25 types deep took 14 GB", the 65,536-step E0275 cap "rustc remembers the answers and
goes on"). Fix: index impls by (trait, head constructor of Self) and inherent methods by (head
constructor, name); memoize `find_impl` results for types without unknowns (they are hash-consed,
so a pointer-keyed table works). CONFIRMED by reading; magnitudes estimated, not measured.

**RS-P2 (medium) Nothing derived from syntax is cached: signatures, environments, field types,
trait paths, supertrait tests.** `Program::signature_of` / `environment_of` (program.cpp:573-608)
re-`convert` every parameter type on each call, and are called per call expression, per `is_callable`,
per `settle_once` round; `field_type` (layout.cpp:46-53) re-converts the field's `TypeSyntax` on
every field access, pattern, `has_cell`, `needs_drop`, layout; `Unit::trait_of_path` re-resolves the
path (hash lookups plus `is_named(.., "crate"|"self"|"super")` string compares, names.cpp ~146-163)
for every bound on every query; `extends` recurses through supertrait paths each time
(program.cpp:138-153); `is_trait_in_scope` scans all definitions of the module chain and of the
std prelude per candidate (names.cpp ~211-223); `associated_type(Type*, Name)` tries **every trait
of the unit** that declares the name (traits.cpp:608-620; with core, hundreds of traits, each a
`satisfies`). Fix: resolve each `Path` once (store the `Definitions*`/`Trait*` in the node: these do
not depend on the instance), cache `field_type` and signatures on the hash-consed `Type`.
CONFIRMED.

**RS-P3 (medium) An array length or const-generic argument that is more than arithmetic is re-run
in the interpreter every time its type syntax is converted.** 73c58b26c3, 7190be59c5.
`Program::constant_of` (constant.cpp:555-590) -> `evaluate_whole` (evaluate.cpp:482-500): allocates
a fresh `Constant` in the pool, constructs a `Checker`, checks the expression, builds a VIR function
in a new `vir::Unit`, saves it, runs it (cap 20M steps), frees the unit. No cache keyed by the
expression. Since `convert`/`field_type`/`signature_of` are uncached (RS-P2), `struct S { a: [u8;
size_of::<u64>() * 2] }` pays that on every `s.a`, every layout, every signature mentioning `S`'s
field, in every instance. Named constants (`Constant::is_evaluated`, `is_written`) and associated
constants (`Type::value`) *are* cached, so the fix is small: cache the `Bits` on the `Expression`
when `!uses_parameter && !in.is_stale`. CONFIRMED by reading.

**RS-P4 (medium) Each interpreted call scans the pending work lists.** 73c58b26c3.
`run_function` -> `CrateLowering::make_now` (evaluate.cpp:83-109) is the interpreter's
`host->function` callback, invoked on every executed call (`src/vir/interpret.cpp:2404`, no cache
on the interpreter side). It constructs a `vir::ContextScope` and linearly compares `symbol`
against every entry of `pending` and `pending_closures`, and removes a hit by shifting the tail.
n = interpreted calls (bounded only by the 20M-step budget) x pending instances (hundreds to
thousands once function lowering has started, since constants are also run lazily from bodies).
`size_of_data` (evaluate.cpp:282-292) similarly scans all of `unit.constants` (core's included) per
query for zero-initialized statics. Fix: test `object.function(symbol)` first and keep a "pending"
bit on the `Type`. CONFIRMED.

**RS-P5 (low) Type table with a fixed 1,024 buckets.** types.h:306, types.cpp:140. Every instance,
closure, tuple, reference and every distinct array length (`Type::Kind::Constant`) is an entry;
chains grow as n/1024. Also `types.resolve(...)->has_unknown` (traits.cpp:749, 313, 397-398) builds a
new `Type` just to read a flag when the type has an unknown (RS-M1). CONFIRMED.

**RS-P6 (low) The whole library is lexed and parsed for every crate.** compile.cpp:49-52: the
stand-in (about 1,900 lines of Rust with macros) on every compile; with `--sysroot` core 1.49's
listed files (most of 85k lines), then `collect_items` over all of it. No prefix snapshot as the
C++ side has. For a hobby front end that is acceptable; it is the fixed cost floor per `.rs`.
CONFIRMED by reading, not measured.

**RS-P7 (low) `Checker::settle` re-solves every open instance and projection whenever any open type
is needed.** check.cpp:827-891: `settled(t)` -> `settle()` -> up to 100 rounds of `settle_once`,
each calling `satisfies`/`fails` for all `open_instances` and `project` for all projections.
Called from method and field checks on a not-yet-known receiver. In a body with k generic calls
whose types resolve late (iterator chains, closures) that is O(k^2 x trait solving). SUSPECTED
(shape confirmed; needs a long iterator-chain function and a profile).

### 5. MEMORY

**RS-M1 (high) One never-freed pool is both the syntax arena and the scratch space of every type
and trait query.** 95ae9d7b6c and most later ones. `Unit::pool` (unit.cpp:29-47) is freed only when
the crate is done. Allocated from it per *query*, not per entity:
- `TypeTable::unknown()` and `parameter()` (types.cpp:271-298): a full `Type` (about 190 bytes:
  kind flags, `arguments`, `adt/function/trait/found/parameter/closure`, `layout`, `hidden`,
  two `std::optional<bool>`, three lowering fields) per inference variable; `match_impl` makes one
  per generic of every impl it *tries* (traits.cpp:676-678);
- `TypeTable::make` does not intern a type with an unknown part (types.cpp:138-144), so every
  `resolve`, `erase`, `replaced` of such a type allocates a new `Type` plus its argument list, and
  they are called in loops (check.cpp:993-1010 over all expressions, traits.cpp:749 per `find_impl`);
- `pool.list(...)` for every `signature_of`, `arguments_of`, `complete`, `with_self`,
  `found_since`, `match_impl` result; `pool.make<Bound>` + `kept(Environment)` per bound per
  `match_bounds` call (traits.cpp:268-281, 337, 357); `pool.make<GenericScope>` per `open_scope` /
  `with_parameters` (program.cpp:458, 550), i.e. per instance and per `bounded_type` without scope;
- `pool.make<Constant>` per `evaluate_whole` (evaluate.cpp:490); a `Layout` per `laid_out` call even
  when discarded (layout.cpp:163, 292).
Peak memory therefore grows with (trait questions asked) x (impls tried), across all instances.
The plan's "a literal 25 types deep took 14 GB" was this mechanism, fixed there by asking less, not
by freeing. Fix: a second, markable scratch arena for a check (`common/region.h` has marks) that is
released when `Checker::finish` has erased the results into interned types; a 16-byte record for
inference variables. CONFIRMED by reading; no measurement.

**RS-M2 (medium) Fat nodes.** 95ae9d7b6c, 5fc89cd8ea. `Token` is 80 bytes (syntax.h:227-237:
`Bits value` forces 16-byte alignment; `double`, two `Name`s and a `List` on every token, used only
by literals), and macro expansion materializes tokens (cap 2^22 tokens per crate, macros.cpp:260;
"1 to 2 GB" in the plan, KNOWN). `MacroNode` embeds a `Token`. `Expression` (syntax.h:451-590) is
one struct for 39 kinds at roughly 350 bytes: five `List`s, `Bits`, `double`, ten pointers of
syntax plus about 100 bytes of checker results, for a literal as for a `match`. `Pattern` about 200
bytes with two `Bits`. Fix: literal payload out of line for tokens (48 -> 32 bytes is easy);
per-kind payloads for expressions; results out of the node (RS-A1). CONFIRMED by counting fields,
sizes not measured.

**RS-M3 (medium) Every nesting level of compile-time evaluation reserves another complete VIR
context for the life of the thread.** 73c58b26c3. `vir::ContextScope` (`src/vir/vir.cpp:90-94`)
switches to `outer->inner`, created on first use by `context_get()`, which `vreserve`s about 25
arrays sized for `VIR_MAX_INS = 2^28` instructions, `2^24` blocks, `2^28` extra words
(`src/vir/vir.cpp:42-86`, `src/include/vir/vir.h:725-730`): on the order of 20-30 GB of address
space per context (untouched, but reserved and mapped). Scopes are opened in `CrateLowering::run`
(evaluate.cpp:313), `make_now` (evaluate.cpp:85) and `run_checked` (lower-statics.cpp:470), which
nest: run -> interpreter -> make_now -> lowering -> run ..., up to `run_depth` 64 and beyond for
anonymous constants. They are never unmapped, and in vccd they stay with the worker thread after
the Rust job. A crate with one computed constant already holds three contexts. This is against the
"reservations at most clang's" goal and may hit `vm.max_map_count` or `ulimit -v` setups where
reservations count. Fix: build constant functions in a small, growable context (they are tiny), or
release inner contexts when the outermost scope ends. CONFIRMED by reading (sizes from the
constants, not measured).

**RS-M4 (low, KNOWN) A static's whole image is allocated in the compiler** (`StaticData::bytes`,
lower-statics.cpp `resize_to_zeros`), and `ObjectUnit::end_data` scans all of it for zeros
(object.cpp:146-149). `static BUF: [u8; 1 << 30] = [0; 1 << 30];` allocates and scans 1 GB. In the
plan.

### 6. CORRECTNESS (tripped over, not hunted)

**RS-C1 (medium, SUSPECTED) No stack guard in the lowering's recursion.** The parser and checker
stop at 1,000 levels or `port::stack_guard_low()` (parser.h:279-283, check-expressions.cpp:969,
check-control.cpp:147). `FunctionLowering::evaluate` / `evaluate_kind` / `match_pattern` /
`reach` recurse over the same tree with no guard (no `stack_guard` in any `lower-*.cpp`), and their
frames hold `OwnedArray`s and `Reached` pairs, likely larger than the checker's. An expression that
passes the checker near its limit can overflow the stack in the lowering, also on the interpreter
path where the lowering runs nested inside a check. `TypeTable::resolve/erase/unify/contains/spell`
and `CrateLowering::scalar_fields`/`keep` (limit 1000 there) recurse over types whose depth is
bounded only by `parts <= 2^16` per instance (lower.cpp:207). Settle with a 900-deep
parenthesized/unary expression at -O0 under an 8 MB stack. Fix: the same `stack_guard_low()` test at
`FunctionLowering::evaluate`.

**RS-C2 (low) `ObjectUnit::target()` maps anything that is not x86-64 Linux/Win64 or Darwin to
arm64 Linux** (object.cpp:12-22, `default:`), and Win64 to `X8664linux` with a `microsoft` flag.
Fine for today's three targets; a new target silently gets arm64's ABI. And pointer size 8 is a
literal in layout.cpp:166, lower.cpp:517-528, evaluate.cpp. CONFIRMED, latent.

**RS-C3 (low) "an array type is too big" is reported at `Location{}`** (layout.cpp:196), i.e. line 1
column 1 of the library text, with the stand-in's source line shown. CONFIRMED.

### 7. Open PR #1620 (origin/claude/rust-alloc, 14 commits, +4,372/-657 in the front end)

Read: commit messages, `compile.cpp`, `standard.cpp`, the diffs of `traits.cpp`, `program.cpp`,
`lower.cpp` (a939b8a6b6), the first 300 and last 40 lines of `lower-drops.cpp`, the head of
`parse-derives.cpp`. Everything in sections 1-6 still holds on the branch (no caching, pool, tree
annotations); the PR adds to RS-A1/RS-O1 (`Local::owned/owned_of`, `Owned` records in the unit pool
per lowered function) and to RS-P6 (alloc, std, libc, hashbrown and cfg-if are parsed for every
crate when the sysroot has them).

**RS-A7 (medium, open PR) std's dependencies and module list are tables in the compiler.**
fa07b94e62, ba79a0bf6b. `compile.cpp` `vendored` table: `cfg_if`, `libc`, `hashbrown` by name, path
under `vendor/` and edition; `standard.cpp` replaces std 1.49's `lib.rs` with a hand-written module
list, re-exports, a stubbed `backtrace` and `panicking` (`r#try` returns `Ok(f())`), `__start`, and
the allocator shims. There is no `--extern`/`extern crate` mechanism for a user's crates, but one
for exactly these three. It is the same decision as prelude.cpp's core file list (RS-A4) and is
pinned to 1.49. Harm: a different rust-src version or std layout silently changes behaviour or
fails in the stand-in text; the house rule against hard-coding one library is bent for the
language's own library, which the plan accepts. Fix: `--extern name=path` in the driver and std's
real `lib.rs` with `cfg`s (the parser already has cfg). CONFIRMED.

**RS-A8 (medium, open PR) "Twins": of two impls with the same header the first is used, because
std writes the second in terms of it.** a991d258ff, traits.cpp on the branch (`may_have_twin`,
`is_same_header`, the `is_twin` branch of `find_impl`). `dyn Any` and `dyn Any + Send` are one
`Type` (auto traits are not part of an object type, types.h "null: only auto traits"), so
`impl dyn Any` and `impl dyn Any + Send` collide, and the solver picks one by position with a
comment about how std is written. A user's `impl Tr for Box<dyn A>` and `impl Tr for Box<dyn A +
Send>` with different bodies gets the first one for both, silently: a miscompile of valid code
instead of a refusal. Fix: keep the auto traits in `Type::Kind::Object` (a bit set in `length` or
`bits`), which removes the special case. CONFIRMED by reading the diff.

**RS-A9 (medium, open PR) Ownership errors are found by the lowering, per lowered instance, and
depend on the builder's state.** 9baa33af8b, 52e477cf87. E0507 (`refuse_move`, lower-drops.cpp:272:
`if (!b.is_terminated()) unit.error(...)`) and E0509 (`plan_move`) are language errors issued while
VIR is built. So (a) a body that is never lowered (the new `check_unused` path, a generic function
nobody calls) is not checked for them, (b) the same error is found again per instance (deduplicated
only by `Unit::report`'s place+code list), (c) whether it is reported depends on whether the
current VIR block is terminated. And the plan of what moves (`CaptureWalk` via `find_moves`,
check-closures.cpp:751) is a different walk from the one that performs the moves
(`FunctionLowering::move_out` / `moved_from`), with `VBUG("a value moves that was not planned to")`
when they disagree (lower-drops.cpp:286): any construct the two walks classify differently is an
internal compiler error on user code. Fix: run the move plan in the checker's `finish` (it already
runs `find_captures` there with the same walker), store the result per place, and report there.
CONFIRMED by reading.

**RS-C5 (medium, open PR, SUSPECTED) `check_unused` can reject a valid unused generic function.**
a939b8a6b6. `CrateLowering::check_unused` (lower.cpp on the branch, ~431-467) checks each
never-instantiated generic function with `()` standing for every type parameter
(`Program::some_argument`). During the check `T` is opaque, but `Checker::finish` ends with
`erase()` and then `program.layout_of(t)` for every expression's type (check.cpp ~1121-1128 on the
branch). For `struct W<I: Iterator> { last: Option<I::Item>, it: I }` and an uncalled
`fn f<I: Iterator>(w: &W<I>) { let _ = &w.it; }`, the erased type is `W<()>`; `layout_of` ->
`field_type` -> `convert(I::Item)` with `I = ()` -> `trait_declaring` finds `Iterator`,
`associated_type` -> `project` -> `find_impl(Iterator for ())` = none -> null ->
`converted` reports E0220 "associated type `Item` not found" (program.cpp:377-379, unchanged on the
branch). `Program::projected` has the escape for this ("a type the bounds do not hold for is not
instantiated with", traits.cpp:475) but `field_type` does not. The commit message says core's,
alloc's and std's generics pass, yet `check_unused` skips `in_core` functions, so they are not what
runs. Settle with exactly that six-line program in `rust-run`. Fix: do not lay out erased types in
the unused check (skip the last loop of `finish` when the instance is the "any" one), or check
without erasing.

**RS-D5 (low, open PR) Two derive mechanisms.** fa07b94e62. `parse-derives.cpp` (229 lines) writes
`impl Default`/`impl Hash` as Rust *text* that is lexed and parsed where the type is; the other
seven derives are marker traits (`__EqualParts` ...) plus field-walking intrinsics in the lowering
(`equal_parts`, `order_parts`, `clone_parts`, `format_parts`, lower-calls.cpp) plus `parts_satisfy`
in the solver and the `derived_needs` table in check.cpp:270. Each new derive must pick one; the
text one is the general mechanism (it needs nothing from the solver or the lowering). Fix: move the
seven to generated impls and delete the `*Parts` markers and intrinsics; that also removes the
"fields of a generic struct are not checked for derive(Copy)" gap. CONFIRMED.

**RS-P8 (low, open PR) Specialization now compares impls pairwise inside `find_impl`.**
ba79a0bf6b, fa07b94e62. `is_part_of` (two calls per pair) does `open_generics` (a pool
`GenericScope` and parameter `Type`s each time) and a full `match_impl`; `is_same_header` converts
both headers. Per trait question on a specialized trait, uncached, on top of RS-P1.
`Program::is_coercible` resolves the self-type path of every `CoerceUnsized` impl per coercion
test. CONFIRMED by reading the diff.

## Commit log

Method actually used: all 29 merged commit messages and stats were read; the diff was read only
where noted. The code was reviewed in the current files. Files read in full: `unit.h`, `types.h`,
`program.h`, `syntax.h`, `lower.h`, `checker.h`, `object.h`, `macros.h`, `intrinsics.h`,
`compile.cpp`, `unit.cpp`, `object.cpp`, `lower.cpp`, `evaluate.cpp`, `constant.cpp`, `program.cpp`,
`traits.cpp`, `layout.cpp`. Read in part: `types.cpp` (making, unification), `check.cpp`
(check_function, hidden_type, settle, erase, finish), `check-calls.cpp` (method and path lookup),
`names.cpp` (tables, resolve, collector head), `prelude.cpp` (head, tail, structure),
`lower-statics.cpp` (constants, statics), `lower-wide.cpp` (head), `macros.cpp`,
`parse-items.cpp`, `parse-builtin-macros.cpp`, `lower-control.cpp`, `lower-patterns.cpp` (excerpts).
Not read: `lexer.cpp`, `parse-expressions.cpp`, `parse-types.cpp`, `parse-macros.cpp`,
`parse-format.cpp`, `check-expressions.cpp`, `check-control.cpp`, `check-patterns.cpp`,
`check-closures.cpp`, `exhaustive.cpp`, `lower-expressions.cpp`, `lower-calls.cpp`,
`lower-arithmetic.cpp`, `mangle.cpp`, `objects.cpp`, the tests.

Merged:
- 95ae9d7b6c: resulting files reviewed as above (about 45% of the lines read). RS-A1, RS-O1, RS-M1, RS-M2, RS-P1, RS-P2, RS-P5, RS-P6, RS-D3, RS-D4, RS-C1, RS-C2, RS-C3
- ca820c46f9: message + stat; `names.cpp` read in part. RS-P2 (trait_of_path, is_trait_in_scope)
- 5fc89cd8ea: message + stat; `macros.h` read, `macros.cpp`/`parse-macros.cpp` skimmed. RS-M2 (Token, 2^22 cap KNOWN)
- 4947d578e1: message only. ok (fixes; guards seen in current code)
- ab22c0fa8f: message only; superseded by 62be2b241f
- b05ebe15ac: message only. ok
- b30d339f6d: message; `traits.cpp`, `constant.cpp` read in full. RS-A3, RS-P1, RS-P7, RS-D2
- 0358e47c3a: message + stat; prelude's core list read. RS-A4, RS-A5
- f1decc9df7: message only. ok
- 62be2b241f: message; `program.cpp` with_parameters/erase read. RS-A1 (the half that would allow check-once)
- d2b60cced3: message; `find_impl`/`match_impl` read. RS-P1, RS-M1 (the 14 GB note)
- f9b3456655: message only. ok
- d6136f0807: message only. ok
- cfe858c0ae: message; `hidden_type`, `check_function` read; `check-closures.cpp` not read. RS-A1, RS-O2
- c5279c01f3: message; begin_item/names_missing read. RS-A5
- 317a1aaa7e: message only. not read
- f27b027aa6: message only. ok
- ba78d2bfc9: message only; layout/hidden depth guards seen. ok
- dd2d10a352: message; `lower-wide.cpp` head read, compared by function list with the C++ files. RS-D1
- 7190be59c5: message; `constant_of`, `convert_argument` read. RS-P3
- 73c58b26c3: diff of the shared files read (`vir.h`, `vir.cpp`, `interpret.h`, `ast-builder`, `gen.h`); `interpret.cpp`'s 362 added lines only grepped; `evaluate.cpp` read in full. RS-A2, RS-P3, RS-P4, RS-M3, RS-O3
- 7c1ab35a12: message only. not read (slice patterns, Index, destructors)
- 69ce34a9cf: message only. not read
- 259c21d7e3: message (first lines); `keep`/`keep_address`, `constant_symbol` read. ok (the `interned` linear search is per run, small)
- 9c30d4f8b1: message not read in full; not read
- 3880df7e09: not read (6 lines)
- b152ee917e: message not read; `objects.cpp` not read
- 8b554423e7: message not read; prelude's `formatting` part and `parse-format.cpp` not read
- 16b9129150: not read

Open PR #1620:
- 9baa33af8b: message; `lower-drops.cpp` read in part. RS-A9
- ba79a0bf6b: message; `compile.cpp`, `standard.cpp`, traits/program diffs read. RS-A7, RS-P8
- a14ad659e2: message only
- bd38f1caca: message only
- fa07b94e62: message; `standard.cpp` full text, `parse-derives.cpp` head. RS-A7, RS-D5, RS-P8
- a991d258ff: message; twins code in the traits diff. RS-A8
- b38f85234d: message only
- a939b8a6b6: diff of lower.cpp/check.cpp read. RS-C5
- 52e477cf87: message; find_moves/CaptureWalk located. RS-A9
- ee194f2368: message only
- 89fc0d431a, b7ab15fc88: docs, not read
- 82912a6718: message + stat (driver `--edition`); not read
- ae2291bd7b: message only
