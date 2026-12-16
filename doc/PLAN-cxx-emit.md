# Plan: the unit layer of the C++ front end (steps U0-U6)

Status: proposal, 2026-12-09.  Nothing built.  Scoping facts below were read
from the source, not measured.

This plan is the structure behind PLAN-cxx-vir.md's CV5, CV6 and CV8: what
`lower/` (`CLowering`, 15,973 lines) still gives the direct builder
(`codegen/function.cpp`, class `Emitter`), and how to move it into typed code
that does not build C's AST, so `lower/` can be deleted.

## Why

`direct_function` (`lower/definitions.cpp:911`) hands the builder about 35
`request.*` callbacks, each a `void *self` function reading `CLowering`
state.  Three problems:

1. The symbols (`symbol_of`, `special_symbol_of`, `base_symbol_of`), strings,
   vtable/VTT/typeinfo symbols, guards and thread-local wrappers are C AST
   symbols created in `frontend/c/ast-builder.cpp`.  The back end emits them
   from there, so `lower/` cannot go while they stay.
2. Some callbacks exist for a side effect (`direct_throw_symbols`,
   `direct_hooks`, `direct_dynamic_cast` build dummy C calls so that `__cxa_*`
   is declared).
3. Everything is a bare `uint32_t` (symbol, C expression, label, string with
   a `1U << 28` tag), `0` means failure, and results come back through
   out-parameters.

## Target shape

```
sema/                     meaning (lookup gathered in sema/lookup/, U5)
abi/                      layout, mangling, vtable and typeinfo contents:
                          pure data from sema
emit/                     the unit layer (new): symbol table, data objects,
                          strings, guards, emission order and linkage
vir-build/ (today codegen/)   function bodies to VIR; reads emit/ through
                          one typed interface
lower/                    old C-AST path, deleted at U6
```

`vir/` keeps depending on nothing in `frontend/`.  Symbol and data knowledge
reaches the builder through an interface the builder owns (`SymbolSource`),
not through VIR.

## Rules for every step

- Typed handles (`SymbolIndex`, `StringIndex`, `LabelIndex`, as `EntityIndex`
  and `TypeIndex`), absence as a type and not `0` or an out-parameter,
  `enum class`, designated initializers, `override`, no `void *` context, no
  ternaries.  Only the `vtest check std-headers` allowlist's headers.
- A step cuts lines as well (the net count goes in the step's status).
- Object output stays byte for byte: `cxx-mangle-same.py --against`,
  `cxx-reuse.py`, `cxx-run.py` `-O0` symbols = clang's.
- Renames are their own commits (`git mv`, no content change), made when no
  PR on those files is in flight (#1154 and the V8 fix PRs are today).

## Steps

### U0 This plan and the typed interface
`SymbolSource` (abstract, in the builder's directory), the handle types, and
a `CLowering` adapter implementing it; `FunctionRequest`'s function pointers
become calls on it, one callback group at a time (symbols, vtables and VTTs,
typeinfo, throw and filter symbols, guards, strings, labels and asm records).
No behaviour change.  Status 2026-12-09: `SymbolIndex` done for
`symbol_of`, `special_symbol_of`, `base_symbol_of`, `vtt_symbol_of`,
`address_point`, `typeinfo_symbol`, `cpu_symbol`, `memset_symbol`,
`nan_symbol` (`cxx-run.py` -O0123 passes); left: `StringIndex` and
`LabelIndex`, the guard/throw/filter structs' raw fields, `SymbolSource`.
Gate: `cxx-run.py -O 0123`, `cxx-mangle-same.py`,
`cxx-fe-bench.py` (+0.5% budget).

### U1 Callbacks that need no symbol
Status 2026-12-09: `asm_string` and `instruction_call` done (now `Emitter`
members over the analysis).  The rest of this list cannot move before U2:
`filter`, `eh`, `throw` and `hooks` need the typeinfo and `__cxa_*` symbols,
`integer_value` and `static_initialized` need the C folder's verdicts to be
reproduced exactly, `source_location` builds a C object for the non-numeric
kinds.
Computed from `SemanticAnalysis` alone: `asm_string`, `instruction_call`,
`machine_asm`, `stencil`, `object_size`, `filter` types, the `eh`, `throw` and
`hooks` symbol names (no dummy `runtime_call`), `source_location` numbers,
`integer_value` and `static_initialized` (one evaluator, the analysis's, not
the C folder: check they agree on cxx/run and the spec examples).  Gate as U0
plus `cxx-spec-conformance.py --check`, `vcc-eh.py`.

### U2 Symbol table from sema
Name, linkage, flags and mangled name per entity as plain data (`emit/`);
the builder's `symbol_of` family reads it.  Gate: `cxx-mangle-same.py`
identity over cxx/run, clang's mangling tests, json, Stockfish.

Scoping of U2 (read `lower/symbols.cpp:207-442`, 2026-12-09): `CLowering::symbol`
is not a table lookup but 230 lines that (1) refuse by failure records
(`unsupported_body`, `dropped_functions`, deleted functions, deferred
member bodies), (2) mark `used_symbols` (an input of the drop decision, U4),
(3) pick the structor variant (clang's RAUW rule for internal structors),
(4) build the C type (`entity_type`, `structor_type`, `writable_type`: const
dropped when the initializer is dynamic or the class has a destructor or a
mutable member), (5) mangle (`itanium_symbol_name`), (6) choose storage,
linkage, COMDAT and thread flags (`symbol_linkage`, static locals of inline
functions weak), (7) set visibility, attributes and `asm` labels, and (8)
record debug type, scope, owner, class and name, then `toplevel` it.  A
sema-only symbol record therefore needs, in this order: the refusal and
drop rules as analysis queries (U4's inputs), the "writable" test, and a
debug-info record in the analysis's types; the back end must then accept
that record where it takes an `AstSymbol` (C and the C walker still make
those).  Status 2026-12-09: U2b's first piece is done: `symbol_linkage_of` and
`type_without_linkage` are in `frontend/cplusplus/emit/symbol-linkage.cpp`
(typed `SymbolLinkage`, no `cc::` constants); `CLowering::symbol_linkage` maps
it.  `cxx-run.py` -O0123 passes (a first version that reset storage in the
weak-static-member case failed one program: the harness caught it).  Visibility is done too (`emit/symbol-visibility.cpp`, `VisibilityRules`,
`SymbolVisibility`; objects byte for byte with the main build over 796
compiles of cxx/run, default and `-fvisibility=hidden
-fvisibility-inlines-hidden`).  Attributes too (`emit/symbol-attributes.cpp`, `SymbolAttributes`: flags,
preserve, keep, constructor/destructor and priority, cleanup, section,
alignment; 996 compiles byte for byte).  U2a's analysis-only rules are done too (`emit/symbol-rules.cpp`:
`symbol_refusal_early`, `symbol_refusal_entity`, `structor_variant_used`,
`structor_with_virtual_bases`; 593 compiles byte for byte); the
`dropped_functions` and `used_symbols` parts stay with `CLowering` until U4.
U2b: the "writable" test of the symbol's type is `symbol_object_const`, `symbol_object_written` and `has_mutable_subobject` in `emit/symbol-rules.cpp` (the C type itself stays with `CLowering` until U2c); the mangled name call is `itanium_symbol_name`, already a function of the analysis alone, so it needs no wrapper.  Done 2026-12-10.

So U2 is split: U2a refusal/drop/variant rules as pure functions
with the old `symbol` calling them; U2b linkage/visibility/flags as a
`SymbolInfo` computed from the entity; U2c the back end taking a
`SymbolInfo` beside `AstSymbol`; U2d debug records.  Each keeps
`cxx-mangle-same.py` identity.

Scoping of U2c (read 2026-12-09): a symbol reference in a built function is
`vir::Op::Symaddr` whose operand is the C builder's symbol index
(`FunctionBuilder::symbol_address(uint32_t)`, `gen/function-builder.cpp:661`);
the back end resolves it through the code generator's symbol machinery
(`codegen/symbol-name.cpp`, `unit-emit.cpp`, `data-objects.cpp`,
`function-output.cpp`, `eh-table.cpp`, `debug-unit.cpp`, and the arch
`func.cpp`/`eh.cpp`/`lower.cpp`), which read `AstSymbol`.  VIR's own
`vir::Unit` has a `UnitSymbol` table (name, kind, alignment, data items) but
it serves the text form and virtest, not the compiler's output.  So U2c is:
make one unit symbol table the compiler's (name, linkage, visibility,
`SymbolAttributes`, debug record, data items) that the C builder fills when
it makes an `AstSymbol` and `emit/` fills without it; `Symaddr` indexes it;
the code generator files above read it.  Measured: the code generator reads `cc::Sym` (the C builder's symbol
record, with its `flags`, `kind`, `body`) through the `AST_SYMBOL`/`Sym`
accessors at 279 places in `codegen/` and `arch/*/codegen/`, and it reads
the C AST's types (`T(c,t)`, `KIND(c,t)`, `codegen_type_size`) for sizes
and layout, so U3's data objects need a type model that is not the C AST's
as well as a symbol table.  Run `vcc-ctests.py`
at -O0..3 on both targets for every step, since C goes through the same
table.  The `SymbolIndex` handle of U0 is that table's index type.

### U3 Data objects without the C AST
Status 2026-12-09: string literals and predefined names are first.
`emit/string-literal-data.cpp` makes their bytes from the analysis
(`StringLiteralData`); `ast_builder_string_data` puts them in the code
generator's string table with no C node and no C type (the direct builder's
`string_of` no longer builds a C AST string; `CLowering` still makes the
node for the walker).  1386 compiles byte for byte, `cxx-run.py` -O0123 and
the vcc suite pass.  Second: the source-location objects (`.L__srcloc.N`): `cc::RawData`
(bytes and `RawRelocation`s, `ast_builder_symbol_raw_data`, `Sym::raw`) is a
variable's content with no initializer tree; `codegen_data_object_emit`
stores it before the body.  `CLowering::SourceLocation` builds the object
from it (assumes the library's `{const char *, const char *, unsigned,
unsigned}`, as its four initializer values did).  Objects byte for byte
(24 compiles of the source-location tests, -O0/-O1/-O2 -g), `cxx-run.py`
-O0123 and the vcc suite pass.  Third: the typeinfo name strings (`_ZTS...`) are raw data too, so they no
longer take a number in the string table: `.L.str.N` labels after a typeinfo
name are numbered lower and contiguous (clang's are `.L.str`, `.L.str.1`,
...; the first still differs).  Objects differ from the main build in those
local labels on 34 of 314 compiles of tests with classes; `cxx-run.py`
-O0123 and `cxx-reuse.py` pass.  Fourth: the typeinfo objects (`_ZTI...`, also the fundamental ones) are
raw data: `CLowering::define_table` takes `TableEntry`s (a symbol and an
addend, or a number) and makes the bytes and `RawRelocation`s; no C
cast/index nodes.  `-S` text equal to the main build's modulo `.L.str`
numbers over 750 compiles (x86-64 and arm64, -O0 and -O2 -fexceptions).
Fifth: virtual tables, construction tables and VTTs use `define_table` too
(`cxx-run.py` -O0123 10744 passed; -S equal modulo `.L.str` over 558
compiles).  Next: the noop frame and the static initializers.
VIR's unit model already has `Data` and `ThreadData` entries whose items
include `ptr @x+4`, `bytes`, `zero` (`include/vir/vir.h` `Item`), so no new
record kind is needed first; what is not checked is whether it covers
COMDAT groups, alignment and section choice.  Then, one at a time and each a CV step's content: string
pool, typeinfo, vtables and VTTs (CV5), static storage, guards,
thread-locals, COMDAT (CV6).  Gate: objects byte for byte, `cxx-reuse.py`,
`cxx-thread.py`, `vcc-abi.py cxx`.

### U4 The unit driver
Status 2026-12-09: the nounwind inference's fixpoint is `infer_may_throw`
(`emit/nothrow-inference.cpp`, over `ThrowSummary` records);
`CLowering::non_throwing_inference` applies its result to the C symbols and
wrappers.  693 compiles byte for byte, `vcc-eh.py` 344/344.  The drop decision too: `definition_policy` and `definition_waits_for_use`
(`emit/definition-policy.cpp`; 1584 compiles byte for byte, `cxx-prefix.py`
0 differ); `function_definition_or_drop` keeps the use bookkeeping
(`used_symbols`, waiting list, dropped failures).  The two worklist loops (`lower_waiting_functions`,
`complete_variants`) are `drain_waiting_functions` / `drain_variants`
(`include/frontend/cplusplus/emission-worklist.h`), `CLowering` passing its
definition as a callback (700 compiles equal modulo labels, `cxx-reuse.py`
2682 identical).  Left: the use bookkeeping (`used_symbols`, waiting list,
dropped failures) and the callback bodies, which lower to C.
Emission order and linkage decisions (`function_definition_or_drop`,
`lower_waiting_functions`, `complete_variants`, `non_throwing_inference`,
explicit instantiations) out of `CLowering` into `emit/`.  Risk: symbol order
in the object.  Gate: `cxx-reuse.py` byte for byte, Stockfish, json, Highway.

Status 2026-12-09 (later): the use bookkeeping is `EmissionWorklist`
(`emission-worklist.h`: used flags, waiting list, queued structor variants,
two heaps of positions that keep the order of the repeated scan, so a deep
chain costs n log n); objects byte for byte over cxx/run -O0, cxx-reuse 2691
identical.  The unit interface is `codegen::UnitServices`
(`vir-build/codegen.h`), 34 virtual functions `CLowering` overrides, in place
of 33 function pointers and a `void *context`.  Left in U4: the dropped-
failure records of `function_definition_or_drop`, and the callback bodies,
which still lower to C.

### U5 Directory split
Status 2026-12-09: `emit/` exists (U2); `frontend/cplusplus/codegen/` is
renamed `vir-build/` (pure rename; `cxx-run.py`, `cxx-nullptr.py`,
`cxx-layering.py` unchanged).  `abi/` already is the mangler's; layout and
vtable shape stay in `lower/` until U3.
`git mv` into `abi/`, `emit/`, `vir-build/`; gather name lookup into
`sema/lookup/` only if reading `sema/basic/name-lookup.cpp` and its
neighbours shows it scattered (not read).  `vtest check cxx-layering` extended (done 2026-12-09, checked on a planted include):
`abi/` and `emit/` never include `lower/`.

### U6 Delete `lower/` (= CV8)
When `-fvir-report` prints no `not prebuilt` on cxx/run, the C++ suites,
Stockfish, json, Highway and V8's d8 TUs.  Report net lines.

## What blocks removing the pre-IR (CV9)

The C front end builds the pre-IR through `codegen/walk/` and
`codegen/vir/preir.h`.  Before they go: the C walker as a client of
`codegen/gen/` (CV9) and nothing in `emit/` using `ast-builder.h`.
`direct_asm_statement` and `direct_label_reference` read walker-shaped
records (`asm_records`, `labels`) and move with the C walker.

## Risks

- Conflicts with the open V8 fix PRs on `lower/` and `codegen/` files.
- `integer_value` and `static_initialized` must agree exactly with the C
  folder or object bytes change.
- Symbol order changes break `cxx-reuse.py` identity.
- Step sizes: U3 is the largest and may split.

## U2c measurement (2026-12-09)

Reads of `cc::Sym` fields by the code generators (`codegen/`, `arch/*/codegen`,
`arch/*/vir`; a grep for `sym.FIELD`, `y->FIELD`, `syms[i].FIELD`): `ty` 167,
`flags` 122, `kind` 108, `sc` 104, `body` 80, `name` 70, `loc` 19, `depth` 16,
`next` 9, `val` 8, `align` 6, `raw` 5, `attrs` 4, `tdef` 3; the front end's
scope fields (`shadow`, `psyms`, `plb`, `ple`, `ovl`, `nref`, `defloc`,
`asmname`) none.  So a unit symbol record needs `name`, `kind`, storage,
`flags`, `align`, `attrs`, `raw` and `loc` (cheap, plain data), and two hard
parts: `ty` (a C type: 167 reads, layout through the C AST types) and `body`
(80 reads: function and initializer bodies as C AST).  Order for U2c: the
plain fields first behind an accessor (`SymbolView`), switching consumers
file by file; `ty` next, through a type record the back end owns; `body` last
(it goes away with the walker, PLAN-cxx-vir.md).

U2c, first slice (2026-12-09): `SymbolInfo` / `SymbolInfo::of(c, s)`
(`codegen/codegen-internal.h`, `symbol-name.cpp`): the canonical symbol's
name, kind, storage, block-scope flag and attributes in one value, built from
`cc::Sym` today and from the unit's symbol table later.  `symbol-name.cpp`
reads only that.  Next consumers: only those the direct C++ path reaches.  `prepass.cpp` (43
reads) and the walker (`walk/`, 87) read `ty`, `body` and the C nodes
throughout and go with the pre-IR (PLAN-cxx-vir.md), so converting their
`kind`/`sc`/`flags` reads is churn; they stay on `cc::Sym`.  The direct path
reaches `symbol-name.cpp` (done), `data-objects.cpp`, `unit-emit.cpp`,
`debug-unit.cpp` (18) and VIR's `lower-call.cpp`/`build-attempt.cpp`/
`lowering-driver.cpp`: those are the ones to move, then `ty`.

U2c, the type record, scoped (2026-12-09).  The back ends already ask types
through one seam, `codegen_type_*(c, AstQualifiedType)`: about 25 functions,
most-read `size` 245, `is_float` 97, `is_integer` 61, `is_vector` 59,
`primitive` 57, `is_pointer` 57, `alignment` 40, `is_bitint_big` 40,
`is_bool_vector` 38, `is_signed` 26, `is_record` 25, `is_array` 21.  So the
type record is not a rewrite of 167 reads of `ty`; it is one change behind
that seam: a `BackendType` handle (index into a unit type table: kind,
size, alignment, signedness, element, fields for records) that those 25
functions answer, filled from C types today (`AstQualifiedType` converts to
it) and from sema's types for the direct path.  Steps: (1) `BackendType`
with `of(AstQualifiedType)`, the 25 functions taking it, callers unchanged by
an implicit conversion; (2) the direct path builds `BackendType` from sema
(`TypeIndex`) without creating C types; (3) `SymbolInfo` gains `type`.
Check per step: the C suites -O0..3 on both targets, `-S` bytes against the
main build.

Correction to the type record (2026-12-09): `AstQualifiedType` is already a
flat handle (`type index << 3 | qualifiers`) into `c->types`, which
`ast_builder_type_*` fills without any AST node; the direct path already
makes its types that way.  A second `BackendType` handle would copy that
table, so step 1 is dropped.  What ties the back ends to the C front end is
only where the table lives (`cc::Context`) and that `codegen_type_*` read it
there.  The change is to move the type table (`types`, record/enum member
lists the layout reads) into a unit-owned `TypeTable` that `cc::Context`
points to, and have `codegen_type_*` take that; the C front end keeps
filling the same table.  That is a mechanical, shared-code move (the
`c->types` reads), checked by the C suites -O0..3 on both targets.

U2c, type table, first slice (2026-12-13): `types`, `nty`, `params`, `nparams`,
`tags` and `ntag` are one `AstTypeTable` (`include/frontend/ast.h`), the member
`types` of the AST fields (`c->types.ty[i]`; same layout and order as the loose
fields).  Pure rename of 340 uses in 46 files, found by the compiler.  Checked:
vcc suite 537/537, `cxx-run.py -O0123` 11464 passed, `vcc-sema.py` batch, unity and
`--no-unity` builds, `cplusplus-check`.  Next: `codegen_type_*` and `T(c, t)` take
the `AstTypeTable` instead of `cc::Context`, then the table is built without one.
Second slice (2026-12-13): the 26 `codegen_type_*` predicates take a
`codegen::TypeView` (`codegen-internal.h`: the table by reference, built from a
`cc::Context *` or an `AstTypeTable &`), so callers are unchanged and a unit can
call them with its table alone.  `codegen_type_is_signed` and `_is_darwin_narrow`
stay on `cc::Context` (they read options: plain char's sign, the target).
Checked: vcc-ctests -O0..3 all pass, cxx-run -O0123 11464, unity and
`--no-unity` builds; `vbench.py gate` not run (no perf counters here).  Finding (2026-12-13): the other ~190 `T(c, t)` uses are the walker's and
pre-IR's and go with CV9; the direct path gets its types from
`CLowering::type` (`lower/types.cpp`), so that is what keeps `lower/`.  Slice
3: `emit/basic-type.cpp` (`basic_type_of`, `bit_int_basic_type`: fundamental types
and `_BitInt` as a `BasicType` from the target alone); `CLowering::fundamental`
maps it.  Checked: `cxx-run.py -O0123` 11464, `cxx-reuse.py` 2861 identical,
`cxx-apple.py`.  Slice 4: the calling rules that read the analysis alone are
`emit/call-rules.cpp` (`passed_indirectly`, `nontrivial_object`,
`result_in_memory`, `built_in_place`, `holds_address`, `indirect_parameter`;
`call-rules.h`), free functions over the analysis in place of `CLowering`
members; `lower/` calls them (-84 lines there).  1179 objects of cxx/run -O2
byte for byte against the previous build, `cxx-run.py -O0123` 11464,
`vcc-eh.py` 344/344, `cxx-reuse.py` 2861 identical.  Slice 5: a class as a struct of bytes is planned from the analysis alone
(`emit/class-struct-plan.cpp`, `class_struct_plan`: slots for the virtual table
pointer, members and bases with their tail use, padding, virtual bases, the
empty byte; names and C types stay with `CLowering::class_type`, which walks
the slots; `lower/types.cpp` 708 -> 502 lines).  All 2828 objects of cxx/run
at -O0 -g and at -O2 byte for byte against the previous build, `cxx-run.py`
-O0123 11464, `cxx-reuse.py` 2861 identical, `vcc-eh.py` 344/344,
`cxx-mangle-unit.py` 180 symbols.  Slice 6: `drops_trivial_abi` and `member_object_type` (the object a
non-static member function is called on) are in `emit/call-rules.cpp`;
`entity_type`, `refuse_dropped_trivial_abi` and `virtual-bases.cpp` use them.
All 2828 objects of cxx/run at -O0 -g and -O2 byte for byte, `cxx-run.py`
-O0123 11464, `vcc-eh.py` 344/344.  What is left of function types is the
builder calls themselves (`ast_builder_type_function` with C parameter
types).  U3, constant objects (2026-12-13): a constant-initialized variable as raw
bytes is `RawObjectBuilder` (`emit/raw-object.cpp`, `raw-object.h`): the bytes
and relocations whose targets are entities (`RawObjectTarget`: an address, a
class's virtual table), from the analysis alone; `CLowering::raw_object` makes
the symbols afterwards.  `ConstantData` (the unit's questions of the tree) moved
from `vir-build/` to `emit/constant-data.cpp` and `include/frontend/cplusplus/`.
`lower/definitions.cpp` 2126 -> 1996 lines.  All 2828 objects of cxx/run at
-O0 -g and -O2 byte for byte against the previous build, `cxx-run.py` -O0123
11464, `cxx-thread.py` 44, `vcc-eh.py` 344/344, `cxx-reuse.py` 2861 identical.
Const scalars too (2026-12-13): `build(..., folds_reads)` with the direct
builder only (`cxx_skip_body`: nothing reads a body to fold a const scalar);
with the C body the walker still folds from it.  All 2828 objects of cxx/run
byte for byte at -O0, -O0 -g and -O2, `cxx-run.py` -O0123 11464.
Character arrays initialized by a string literal and 128-bit integers
(`wide_value`) are raw bytes too (direct builder only for the integers).  2824
of 2828 objects of cxx/run byte for byte at -O0 -g and -O2; the four others
(data, dcl.init.string.constant-array, paren-string-init,
static-member-char-array) differ in `.L.str.N` numbers only, as in the typeinfo
names' case above (the literal no longer takes a string-table number);
`cxx-run.py` -O0123 11464.
A reference bound to a variable or function of static storage (the
definition is a `BindReference` of an `Entity`) is a pointer's bytes with one
relocation.  Same 2824 of 2828 objects byte for byte and the same four label-only
differences; `cxx-run.py` -O0123 11464.
Data and function member pointers (`member_pointer_bytes`: the offset or -1;
{ptr, adj} with the virtual flag by target) are bytes too, a non-virtual
function a relocation (`RawObjectTarget::Kind::Function`).  The same 2824 of
2828 objects and four label-only differences; a file of data and function member
pointers (virtual, inherited, null) equal on x86-64, arm64, Darwin and MinGW at
-O0 and -O2.
Left in U3: the objects still given to the back end as a C initializer
(`CLowering::expression` on `x.definition`: references bound to anything else,
thread-locals) and the symbol's C type.

Finding (2026-12-13, after slice 6): what is left of `lower/types.cpp` is
the builder layer.  `CLowering::symbol` gives every symbol a C type
(`ast_builder_symbol(..., t, ...)`, `Sym.ty`), which the back end reads
(data objects: size, alignment, the record's fields; `debug-unit.cpp`: -g's
types; symbol-name, the walker) and the direct path never builds from.
Dropping the C type table for C++ therefore needs the back end's seam first:
a symbol record with its own type (size, alignment, kind, fields for records)
for data objects (U3) and -g's types from sema's (PLAN-debuginfo.md D4).  That
is a design step of its own, not another extraction; the two before it are
`emit/` data objects without a C initializer and debug types from sema.  Left in `CLowering::type`: arrays (a VLA's bound is a C node),
functions and parameters, the C types of the slots, member pointers.

U3, static initializers, first slice (2026-12-09; floats and doubles too): a non-const object of
integer, enumeration or bool type (1, 2, 4 or 8 bytes) constant-initialized
with a value analysis knows is raw data (`CLowering::raw_integer_object`).
A const object stays on the C initializer: the walker folds its reads from
the body, and without it `static const int` is no longer dropped (found by
`is-constant-evaluated-const-initializer`).  So the next slices need either
the fold on VIR (PLAN-vir-passes.md) or a value table the fold reads.

U3, static initializers, aggregates (2026-12-09): `raw_object_bytes` writes a
non-const object of scalars, arrays of them and plain classes of them (no
bases, virtual functions, unions, bit-fields or const members) as bytes at
the members' offsets.  `-S` equals the main build's on all of cxx/run at -O0
(x86-64, arm64) but one test, where only the `.LBB<N>` function number of a
later function is one lower: a function the C path built to lower the
initializer (and then dropped) is no longer built.

Tried and reverted (2026-12-09): const aggregates as raw data.  A const
scalar's body is already one number node (nothing to save), and a const
aggregate's reads are folded from its body somewhere in the walker:
`expr.const.scalar-prvalue-ref-in-fn` kept an unused `static const` class
(`_ZL1X`) once its body was bytes.  So const objects wait for the fold on VIR
or for a bytes-reading fold (`cc::eval` over `Sym::raw`).

U3, const objects: what reads their body (2026-12-09).  Three readers, all of
the C initializer tree: (1) the walker's `walk_global_constant_value_t`
(`codegen/walk/expression.cpp`, a const scalar: `cc::eval` of `body`; a number
node already, so raw saves nothing); (2) the C constant evaluator's object
read (`frontend/c/constant-eval.cpp` ~370-391: `ConstexprObject.init = s->body`,
`clk_main[0]`, `ca[1].index` folded from a const aggregate) and its integer
variable read (~985-1010); (3) the inliner (`codegen/vir/simplify.cpp`) and
tail-borrow, which only test `body != 0`.  Only (2) blocks const aggregates:
`cc::eval` would have to read a typed object out of `Sym::raw` (bytes at a
member path, plus the relocation for an address) instead of walking an
initializer node.  That is a C evaluator change, and with it the whole
`ConstexprObject` path moves off the AST, so it belongs to PLAN-cxx-vir.md
(CV9: "what blocks removing the pre-IR"), not to a U3 slice.

U2c, second slice (2026-12-09): `SymbolInfo` gains `flags` and `has_body`
and `SymbolInfo::of(c, s, canonical)`; `codegen_symbol_is_root` (the unit
driver's root test) reads only that.  vcc suite 532/532 at -O0..3, `-S` of
250 suite files byte-identical to the main build (x86-64, arm64, -O0, -O2).

U2c, third slice (2026-12-09): `SymbolInfo` also carries `body`, `type`, `raw`
and `location`; `codegen_data_object_emit` reads only that.  vcc suite
532/532 at -O0..3, `cxx-run.py` 10748 passed, `-S` of 300 suite files
byte-identical to the main build.  Left of the direct path's readers:
`debug-unit.cpp` (18), the alias block of `unit-emit.cpp`, and the three VIR
files.

U3, const aggregates (2026-12-09): the C evaluator's `constexpr_subobject`
reads a const static object's `Sym::raw` bytes (member by field offset, index
by element size, integer scalars without relocations; unions, bit-fields,
floats, pointers and the constexpr/ICE paths decline), and `raw_object` now
takes const arrays and classes.  cxx-run.py -O0123 10748 passed, cxx-sema
--check unchanged, vcc suite 532/532 at -O0 and -O2.  Const scalars stay on
the tree (an unused one must still be dropped).

Measurement for U6 (2026-12-09): with `-fvir-cxx=only` and the C lowering of
function bodies skipped (an empty C body, the direct builder alone), `cxx-run.py
-O 2` passes 2621 of 2688 programs.  The 67 failures (51 wrong runs, 16
refusals) are what the C body lowering still makes for the direct path:
dynamic initializers and destructor registration of statics, symbols of
temporaries in static initializers, member pointers and constexpr data
(`expr.const-*`, `constexpr-*`), thread-locals, tail calls
(`sibling-calls`), `old-*` aggregate initializers, builtins that read a C
node.  List: bench output of that run.  Next steps, in order: give each
class a direct path (U3's dynamic initializers and member pointers, then
registration), then make `only` skip the C body, then `on`, then delete
`lower/`'s body files (expression, statements, initialization,
operators-and-calls, exceptions, scopes, new-delete: ~7k lines).

U6, the C body skipped (2026-12-09): `-fvir-cxx-skip-body` (developer option,
with `-fvir-cxx=only`) lowers no C body for a C++ function: the direct builder
alone, the static locals' definitions made from the statement tree
(`define_static_locals`).  `cxx-run.py --vflags -fvir-cxx-skip-body`: 10728 of
10752 pass (-O0..3); at -O2 2681 of 2688.  The 7 left: `gnu-asm-operands`
(asm statement record), `labels-as-values` and `gnu-labels-always-inline`
(label addresses), `gnu-builtin-object-size`, `vir-direct-exception-specification`
and `vir-direct-many-handlers` (landing pads for calls that may throw in a
function with a dynamic exception specification or many handlers) and
`vir-direct-thread-local-init` (a VIR limit).  When these pass the option is
the default and the body files of `lower/` go.

U6, all of cxx/run without the C body (2026-12-09): the seven programs pass:
the filter's `__cxa_call_unexpected` and `__cxa_rethrow` are declared when the
direct builder asks, an asm goto record is made on demand, a label's address
is taken through its own callback (`label_address`, which names a label placed
before it), and the thread wrappers are made before any function.
`cxx-run.py --vflags -fvir-cxx-skip-body`: 10752/10752 (-O0..3).  What stands
between this and deleting the body files of `lower/`: `-fvir-cxx=only` and
the option become the default (today off), which needs the other suites
under them: -g, Windows, Stockfish, json, Highway, V8's TUs, vccd.

U6, making it the default (2026-12-09, tried and not kept): with
`-fvir-cxx=only` and `-fvir-cxx-skip-body` as the C++ default for Linux and
Apple targets, cxx-run, cxx-reuse, cxx-depfile, cxx-thread, cxx-debug-lines,
cxx-include-guard and Stockfish's 18 TUs (-c) pass; Windows keeps the C path.
What fails: `vcc-eh.py` 76 of 344 (10 programs: `cxx_array_dtor`,
`cxx_ctor_throw`, `cxx_dynamic_cast_reference`, `cxx_function_try`,
`cxx_many_blocks`, `cxx_member_array_dtor`, `cxx_placement_array_new`,
`cxx_placement_class_argument`, `cxx_placement_trivial_abi`,
`cxx_trivial_abi_arguments`), by the direct builder's refusals: 32 "a call that
may throw where an exception needs a landing pad", 24 "a destructor that may
throw", 8 "a throw where ... a landing pad", 8 "a conversion" (CV4's left
list: partial construction of arrays and new, delegating constructors,
destructors' epilogues), and `vtest suite cxx-mangle-unit` 1 (`_Z6bitintDB7_DU9_` not
emitted).  These come first; then the default, then the deletion.

U6, exceptions (2026-12-09): `dynamic_cast` to a reference is built directly;
`vcc-eh.py --vflags "-fvir-cxx=only -fvir-cxx-skip-body"` passes 276 of 344.
Nine programs are left (68 runs): `cxx_array_dtor`, `cxx_member_array_dtor`
(an element's destructor that may throw: the other elements need a pad),
`cxx_ctor_throw`, `cxx_placement_array_new`, `cxx_placement_class_argument`,
`cxx_placement_trivial_abi`, `cxx_trivial_abi_arguments` (partial construction
of members, arrays and new-expressions on a pad), `cxx_function_try`
(a function-try-block with a dynamic exception specification) and
`cxx_many_blocks` (one -O level).  These are PLAN-cxx-vir.md CV4's left list.

U6, exceptions, later (2026-12-09): a destructor body that throws destroys its
subobjects on the pad (`subobject_cleanups`), the arm64 landing pad table holds
one node per call site; `vcc-eh.py --vflags "-fvir-cxx=only
-fvir-cxx-skip-body"` 288 of 344, `--lsda` 74/74 same structure.  Seven
programs are left: `cxx_placement_array_new`, `cxx_placement_class_argument`,
`cxx_placement_trivial_abi`, `cxx_trivial_abi_arguments` (a placement
deallocation function's class-type arguments, passed by value, kept for the
pad: `save_placement` keeps scalars and glvalues only), `cxx_array_dtor`,
`cxx_member_array_dtor` (an array element's destructor that may throw) and
`cxx_function_try` (a function-try-block around a destructor's subobjects).

U6, exceptions, done (2026-12-09): a throwing destructor's subobjects (members,
member arrays, bases) and `delete[]` of elements whose destructor may throw are
built directly, with pads that destroy the rest; placement new keeps its
deallocation arguments (scalars, glvalues, class prvalues) for the pad.
`vcc-eh.py --vflags "-fvir-cxx=only -fvir-cxx-skip-body"`: 344 of 344; `--lsda`
74/74; cxx-run 10752/10752; cxx-mangle-unit 0 failed.  What is left of U6 is
the flip of the default and deleting `lower/`.

U6, the default (2026-12-09): C++ for Linux and Apple targets is now
`-fvir-cxx=only -fvir-cxx-skip-body` (`vir_aids_resolve`, job.cpp); Windows x64
keeps the C lowering, `-fvir-cxx=off|on` select the old path.  Needed first:
`__builtin_object_size` of a variable's address (`object_remaining`), the libm
builtins as calls, type-generic x86 vector builtins as stencils
(`generic_stencil`), x87 classes in memory, a deleting destructor that may
throw.  Checked: cxx-run 10756/10756 at -O0..3, vcc-eh 344/344 and --lsda
74/74, cxx-reuse, cxx-depfile, cxx-thread, cxx-debug-lines, cxx-include-guard,
cxx-apple, vcc-abi, vccd-test, vcc-ctests (C), Stockfish (23 TUs, `bench`
nodes as clang++'s), json (71 of 71 -c), Highway (134 of 137 linked and passed;
the three lost fail in sema, `[temp.arg.nontype]`, on main too).
`vtest suite cxx-mangle-unit` uses `-fvir-cxx=on` (a `_BitInt` parameter is not built
directly yet); `cxx-sema.py` blessed (lowering_lowered -8: functions only the C
lowering built).  What is left of U6: deleting the body files of `lower/`, the
`off` and `on` options, the type and symbol tables.

Measurement for the deletion (2026-12-09): taking out the seven body files
(`expression`, `statements`, `initialization`, `operators-and-calls`,
`exceptions`, `scopes`, `new-delete`; about 7.5k lines) fails to link on 73
references from `values.cpp` (31 calls of `expression`/`statement`/`block`),
`static-storage.cpp` (24), `virtual-bases.cpp` (13), `definitions.cpp` (13),
`member-pointers.cpp` (10), `symbols.cpp` (1): the data objects and the
dynamic-initialization functions of statics, the virtual-base and vtable data
and the member-pointer constants still build C AST initializers through the
expression lowering.  That is U3's remainder (data objects without the C AST);
it comes before the files can go, and it must keep object bytes identical
(`cxx-reuse.py`, `cxx-mangle-same.py`).

The callers of the seven body files, by function (linker's undefined
references with the files taken out, 2026-12-09): `static-storage.cpp`
(`dynamic_initialization`, `global_initializer`, `guarded_initialization`,
`guarded_by_thread`, `thread_initializer`, `thread_initialization`,
`static_destruction`, `static_initialization`, `initialization`: the
initialization functions of statics that `build_initializer` builds directly
now; these are the first to go once the unit driver stops asking for them),
`definitions.cpp` (`definition_body`, `function_definition`: dead under
`only`; `variable_definition`, `direct_static_initialized`,
`direct_integer_value`, `direct_label_*`, `direct_asm_statement`,
`direct_filter`, `direct_referent`: live, they ask the C evaluator for
constants), `symbols.cpp` (`symbol`, `parameter_object_symbol`: constant data
of statics), `values.cpp` (`conversion`, `discard`, `object`, `read`,
`default_argument`: used by the live ones), `member-pointers.cpp` (the
member-pointer builders, used by `values.cpp`), `virtual-bases.cpp`
(`thunk_body`, `deleting_destructor`, `complete_variant`: dead under `only`;
`vtable_pointer_stores`, `null_checked_offset`).  Order: the dead ones first,
then the constant evaluator's callers (`constant_initializer`,
`integer_value`) onto sema's own constant values.

U6, thunks, deleting and complete-object destructors (2026-12-09): built
without a C body by default (`direct_only()`).  Tried and not kept:
`global_initializer` without `static_initialization`: the direct builder
asks the unit for the symbols of a static's extended temporaries and of its
destructor registration (`static_storage` records, `direct_destroy_array`),
which `static_initialization`'s collection of the initializer makes, so
`vir-direct-global-init` fails ("a static's temporary without a symbol").
The collection (`collect`, `backing_array`, `extend_members`) is what has to
become a walk over the semantic tree before that C lowering can go.

U3, a static's temporaries (2026-12-09): the direct builder asks the unit for
each object of static storage as it needs it (`StaticGuard`-independent
`static_temporary` callback: `_ZGR<owner>_<n>` with n the builder's own count,
the array destroyer), and the unit no longer lowers a static's initializer to
C when the direct builder is alone (`direct_only()`): `global_initializer`,
guarded statics and thread-local ones.  cxx-run 10756/10756, vcc-eh 344/344,
cxx-reuse identical; `cxx-mangle-same --against`: the same symbols, only the
order of local statics in .bss differs.

U2c, fourth slice (2026-12-09): `SymbolInfo` gains `value` (an enumerator's);
`debug-unit.cpp` no longer reads `cc::Sym` at all (enumerations through
`SymbolInfo::of`).  debug-info, cxx-debug-lines and vcc-dwarf (1699/1699)
unchanged.  Left of the direct path's readers: the alias block of
`unit-emit.cpp` and the three VIR files.

U2c, fifth slice (2026-12-09): VIR's `virbuild_inline_callee` reads the
callee's flags, storage and attributes through `SymbolInfo`.  vcc suite
532/532, inline suite, host-dispatch unchanged.

U2c, sixth slice (2026-12-09): `SymbolInfo` gains `align`;
`symbol_defined_here` and `codegen_symbol_is_inline_only` take it; the readers
of `cc::Sym` outside the walker and the pre-IR (pipeline, lower-memory,
lower-control, lower-asm, simplify, pass-table, function-output,
symbol-access, references, `arch/x64/vir/function.cpp`, `arch/a64/codegen/func.cpp`)
read `SymbolInfo::of`.  What still reads `cc::Sym` is the walker, the pre-IR,
`prepass.cpp` and the record optimizers (`opt/`), which go with U6.  vcc-ctests
-O0/-O2/-O3 2380/2380, vcc-x86 2369/2369, cxx-run -O0123 10780/10780,
vcc-dwarf 1699/1699, vcc-eh 344/344.

U2c, the type record, second scoping (2026-12-09): `SymbolInfo.type` is an
`AstQualifiedType`, an index into the C AST's type table that
`codegen_type_*` (`codegen-internal.h`: size at 1142 and 1977, `is_float`,
`is_pointer`, ...) reads through `T(c, t)`; the direct path's symbols get
that handle from `CLowering::type()`.  A type record the back end owns means
(1) a `TypeRecord` table in the unit (kind, size, alignment, element, fields,
qualifiers) behind the same ~25 queries, (2) `CLowering::type()` and the
direct builder both filling it, (3) the C front end filling it from its
AST at the end of a TU, so that `T(c, t)` stays only in the walker and the
pre-IR.  (2) is the step that frees U3's data objects from the C AST; it is
done together with U3's first slice, not before, so the record has its
first consumer.

U3, vtables, first commit (2026-12-09): the layout of virtual tables and VTTs
(`group_*`, `table_shape`, `vtt_*`, `vcall_*`, `subobject_location`) is
`VtableLayout` (`emit/vtable-layout.cpp`, `include/frontend/cplusplus/
vtable-layout.h`), computed from the analysis alone; `lower/vtables.cpp`
807 -> 361 lines and keeps the definitions (`vtable`, `define_table`,
`table_definition`, `vtt_define`), which still make C symbols.  Gates:
`cxx-mangle-same` 2845 inputs, 0 differ; `cxx-reuse` 2690 identical; cxx-run
-O0123 10780/10780; vcc-eh 344/344; vcc-abi 60 pass; cxx-thread 42/42.
Next: the definitions onto the unit symbol table, then typeinfo.

U3, typeinfo (2026-12-09): which library class describes a type, the
object's length, its linkage and its entries are `plan_typeinfo`
(`emit/typeinfo-plan.cpp`, `typeinfo-plan.h`: `TypeinfoPlan`), from the
analysis alone; `CLowering::typeinfo` makes the symbols and the table from
the plan (the pointee objects in the same order, so numbering is unchanged).
Objects byte for byte against the previous commit's binary over all of
cxx/run (-O0), `cxx-mangle-same` 2845 inputs 0 differ, `cxx-reuse` 2690
identical, cxx-run -O0123 10780/10780, vcc-eh 344/344, --lsda 74/74.

U2c step 1 (81aa08802) made `SymbolInfo::of` read `c->usyms`, a snapshot of `c->syms` built at emit.  The snapshot cannot be replaced by direct filling before `lower/` goes: the C lowering of bodies (`off`/`on`) and the C walker read and mutate `c->syms` through the same `ast_builder_*` calls, so a table filled directly would be written twice (a mirror).  The order that avoids it is U6's: delete the C lowering of bodies and the `off`/`on` modes (needs the default flip), then let `define_table`, the vtable/VTT definitions and static storage create their symbols in the table only.

Where U2c-U6 stand (2026-12-09, after 4bcefd9c1): analysis-only parts of the
data objects are in emit/ and ConstantData (VtableLayout, plan_typeinfo,
needs_/exports_thread_wrapper); the back end asks codegen_symbol_count and
codegen_label_count, not c->nsym/c->nlabel.  What is left is one coupled
change: a C++ unit symbol table (a tag bit on the symbol index, or a
separate store) that SymbolInfo::of reads, the driver's per-symbol arrays
(unit-emit.cpp, prepass.cpp: sized by the count) and per-label arrays on it,
then define_table, the vtable/VTT definitions and static storage emitting
into it (they still call cc::ast_builder_symbol), U4's unit driver, U5's
directory split, U6's deletion of lower/ (~14k lines) and the off/on options.

U2c, unit symbol table, step 1 (2026-12-09): `cc::UnitSymbol` (`cc.h`), `c->usyms`/`c->nusym` (`ast.h`),
built by `ast_builder_emit` (every C++ unit, none of C's) from the symbols
the lowering made, same numbering; `SymbolInfo::of`, `codegen_symbol_canonical`,
`codegen_symbol_attributes` and `codegen_symbol_count` read it for such a unit
and `c->syms` stays C's (the C walker keeps its reads, parent's decision).  A
snapshot is the bridge: the next steps make the lowering fill the table
directly and delete it.

PR #1165 CI and review round (2026-12-09): `__sync_*` and/or/xor/nand (and
the `_N`-suffixed names) in the Emitter, a CAS loop as `__atomic_*`'s;
`__builtin_object_size`'s kind through `small_constant` (conversions and
unsigned order of [conv.integral], [expr.arith.conv]); the x86 stencil probe
only for x86-64; static locals of function-try handlers and statement
expressions defined; `-g` keeps the C body until U2d moves the scopes and
variable list to the builder (done: U2d slice 1, 487060720, `-g` is built without it); `-Wpsabi` calls stay with `-fvir-cxx=off`
(TODO.md); consistency baseline blessed (direct default refusals listed).

### Coverage of `lower/` in the default mode (2026-12-13)

A `--coverage` build over src/test/cxx/run (2718 tests without an explicit
`-fvir-cxx` flag, at -O0, -O2 and -O0 -g): `lower/` has 596 functions and 11568
lines; 208 functions (4147 lines) never run, and about 5500 lines run in part.
What still runs is the unit layer, not bodies: `translation_unit`, `symbol`,
`class_type`, `type`, `definition_body` (the static locals, -Wpsabi),
`initializer_list`, `typeinfo`, the vtable and VTT tables, `global_initializer`,
`dynamic_initialization`, `thread_initializer`, `asm_statement`.  Of the data
objects, 549 + 1014 const are raw bytes, 24 member pointers, 29 references, 26
strings, 11 wide integers; the C initializer is still the answer for a const
scalar whose initializer is a Conversion or Binary node (not a Constant), a
class with a non-plain initializer (InitializerList), an Array of such, and
references bound to a non-entity.  Those, then the symbol's C type for -g
(D4), are what is left before `lower/` can go.

Integer, enumeration and bool objects whose initializer is a Conversion or an
operator the analysis evaluates (`CLowering::raw_object`, through the
evaluator's `integer_constant`) are bytes too; 2824 of 2828 objects identical.

What the C initializer still serves in U3 (counts over the tests without an
explicit -fvir-cxx flag): pointers to a string literal (28: needs a symbol for
the literal that the AST builder makes in `string_literal`; the relocation would
need the same `.L.str.N` the walker numbers), pointers to a member or element
(`&s.m`, `&a[2]`: 15, a constant offset on the object's relocation), pointers to
a reference variable (31), and 16 references bound to other than a static
entity; arrays/classes with those leaves follow.  Then D4.

After integer leaves, const members/elements, member and element pointers,
string-literal pointers and reference-variable pointers (2026-12-13), the
fallbacks to the C initializer over the same tests are about 140 (from about
430): 32 classes and 16 arrays with an InitializerList whose leaf is still
refused, 22 + 13 + 4 pointers (Conversion/Binary/Unary: arithmetic, casts of
non-addresses), 16 references bound to a non-entity, 9 + 6 of type 19/18
(complex, vector), 11 scalars (float/double operators).  Then D4.

Null pointer conversions, pointer arithmetic (`p + n`, `&a[5] - 2`) and
float/double operator values (`SemanticAnalysis::floating_constant`) are bytes
too.  What the C initializer still serves (about 70 over the tests without an
explicit -fvir-cxx flag): classes and arrays with a leaf that is a 128-bit
integer or long double (a Constant node holds 64 bits), complex and vector
values, a reference bound to a non-entity, a pointer from an integer
(`reinterpret_cast`), a class with a virtual base.  Then D4: the symbol's C
type, which the back end reads for data-object size and -g.

D4 scope (2026-12-13): `codegen/debug-unit.cpp` (1951 lines) writes every -g
type from the C AST's types (`debug_type_of`, `debug_type_write`,
`debug_types_write`), and data objects take their size and alignment from
`Sym.ty`.  So what stays of `lower/` until D4 is `types.cpp` (sema type ->
`cc` type, now mostly over `emit/basic-type`, `class-struct-plan`) and
`symbols.cpp`; every body-lowering file (`expression`, `statements`,
`operators-and-calls`, `initialization`, `new-delete`, `exceptions`, ...)
goes once the ~70 fallbacks above are bytes.  A second DWARF type writer over
sema types would let the C types go too.

### D4 design: -g types and sizes without the C type table (2026-12-13, proposal)

What reads a symbol's C type today: `debug-unit.cpp` (`debug_type_of(c, s)`
-> `debug_type_queue/label/write`: `DebugType{AstQualifiedType, tdef,
reference}` over `T(c, t)`: kind, base, size, members, enumerators), data
objects (`codegen_type_size`, `codegen_symbol_alignment`, "all const" for
the section), and the call/return lowering of C bodies (gone with them).

Proposal, in steps that each keep the objects identical:
1. A `UnitType` record in the unit layer (what `emit/` already computes:
   `basic_type`, `class_struct_plan`, sizes from `analysis`): kind, size,
   alignment, qualifiers, base/operand, members (name, offset, bit field,
   type), enumerators.  `UnitSymbol` carries `unit_type` besides `Sym.ty`.
2. `data-objects.cpp` takes size, alignment and constness from the symbol's
   `UnitType` when it has one (raw objects: all of them but the fallbacks).
3. `debug-unit.cpp` is made generic over a type source (`TypeView`'s idea:
   one reader over `cc::Ctype`, one over `UnitType`); the C++ symbols use the
   second.  Byte identity is checked by `src/scripts/cxx-debug-lines.py`,
   `src/scripts/debug-info.py` (clang's DWARF) and object comparison at -g.
4. With nothing reading `Sym.ty` of a C++ symbol, `CLowering::type` and
   `symbols.cpp` go, then the body-lowering files.

The risk is step 3: debug-unit's 1951 lines mix reading the type with writing
the DIE; the reader interface has to be cut first (a pure refactor with the C
front end as the other implementation).

D4, a cheaper cut (found by counting debug-unit.cpp's reads, same day):
it reads only a handful of fields of a type (`kind` 17, `flags` 6, `aux` 8,
`size` 4, `base` 5, array count 3), all of the `cc::Ctype` table.  A second
DWARF writer over sema types is therefore not needed: the C type table can
stay as the back end's type table, built by `emit/` instead of `lower/`.  That
is `lower/types.cpp` (496 lines: `type`, `class_type` over
`class_struct_plan`, `data_type`, `parameter_type`, `entity_type`,
`member_function_type`) and `symbols.cpp` (558) moving out of `CLowering` into
a `UnitTypes`/`UnitSymbols` pair in `emit/` that owns the table writes
(U2a/U2b, the typed symbols), after which `lower/` holds only body lowering,
and that goes with the fallbacks.  Next step: `UnitTypes::type(QualifiedType)`
from `CLowering::type`, the members that need `CLowering` state
(`failure`, `tokens`, `target_id`) passed in.

Tried and dropped (2026-12-13): a variable-length array's type as an array of
unknown bound under `cxx_skip_body` (no `full_value` in `CLowering::type`):
three objects differ at -g (`variable-length-array`, `vir-direct-vla`,
`vla-type-ids`): the DWARF subrange carries the bound's value expression.  So
the type builder keeps a way to make the bound's C expression until -g takes
it from the tree; the move out of `lower/` passes that in (a callback or the
bound's SemanticIndex), it does not drop it.

Count after vectors, complex, _Atomic, references to members/elements and
evaluated pointers (2026-12-13): 60 data objects still take the C initializer
over the tests without an explicit -fvir-cxx flag (97 before): 14 classes and
13 arrays with an InitializerList (a leaf of the kinds below), 8 references
(bound to a Call, an Indirection or a ComplexPart), 11 pointers (conversions
from integers, Unary), 8 scalars (128-bit, long double).  The type and symbol
builders (lower/types.cpp, symbols.cpp) and the body-lowering files follow.

Aggregates that hold data member pointers (2026-12-13): `null_member_pointers`
writes -1 at each data member pointer of the object first, the initializer
overwrites; vcc accepted none of these before ("a pointer to data member
zero-initialized as part of an object").  The `.data` of a file of such
aggregates equals clang's byte for byte on x86-64 and arm64 Linux
(`llvm-objdump -s`); test `cxx/run/data-member-pointer-aggregate-constant`.
Also in U3 now: half-precision and long double constants (x87, binary128, a
double), vectors, complex, `_Atomic`, references and pointers to members,
elements and through reference variables, evaluated pointers (offsetof).

Count after bit-fields (2026-12-13): 47 data objects take the C initializer
(60 before).  Most remaining leaves of the 11 arrays and 8 classes are 128-bit
integers (a Constant node holds 64 bits; `SemanticAnalysis::
wide_integer_constant` on a Conversion/Binary leaf gives zeros for
`cxx/run/static-member-specialization-before-definition`'s `Wide(1, 3)`, whose
member initializer shifts an `unsigned __int128`: the evaluator's 128-bit
shift or cast of a constructor argument is not what the C walker computes,
so the 128-bit leaf waits for the evaluator, not for emit/); the others are 8
references bound to a call/indirection/complex part and ~12 pointers.

D4 step 1 (2026-12-13): the C type table is out of `lower/`.  `CTypeTable`
(`include/frontend/cplusplus/c-type-table.h`, `emit/c-type-table.cpp`: the old
`lower/types.cpp` and `debug-names.cpp`, `spelling`, `member_function_pointer_type`)
owns `type`, `class_type`/`class_tag`/`data_type`, `pointee_type`,
`parameter_type`, `entity_type`, `member_function_type`, -g's names and
enumerations, and the tables `records`, `data_records`, `variable_arrays`,
`c_fields`, `tail_reused`, `deferred_*`, `debug_enums`; `CLowering` derives from
it.  A variable length array's bound comes through the virtual
`variable_bound` (the lowering's `full_value`), so -g keeps the DWARF
subrange.  `LoweringFailure` moved to `lowering-failure.h` (emit/ may not
include `lower.h`).  Objects over `cxx/run` at -O0 -g and -O2 byte-identical
(5622), cxx-run -O0123 11468 pass, cxx-reuse, vcc-eh, cxx-thread, cxx-apple,
cxx-layering, cxx-nullptr clean.  Next: `symbols.cpp` (symbol builders, with
`failure`, `unit`, `cover_tables`) as a second base.

D4 step 2 (2026-12-13): the symbol builders are out of `lower/` too.
`CSymbolTable : CTypeTable` (`include/frontend/cplusplus/c-symbol-table.h`,
`emit/c-symbol-table.cpp`) owns `symbol`, `symbol_linkage`, `writable_type`,
`gnu_attributes`, visibility, `describe_entity`, `parameter_object_symbol`,
the tables `symbols`, `complete_symbols`, `deleting_symbols`, `vtables`,
`vtts`, and `constants`, `visibility`, `worklist`, `dropped_functions`,
`declaring_symbols`, `defining_symbol`.  What needs a body is virtual:
`typeinfo`, `parameter_object_value`, `structor_type`, `with_virtual_bases`,
`note_call_may_throw` (CLowering overrides them).  `lower/symbols.cpp` keeps
`special_callee`, `special_call`, `variable_bound`.  Objects over `cxx/run`
at -O0 -g and -O2 byte-identical to step 1 (5622); the harness set as in
step 1 passes.  What is left of `lower/` is body lowering.

Body lowering: what still runs (2026-12-13, measured).  Line coverage of
`lower/` (a `--coverage` v++, `src/test/cxx/run/*.cpp` at -O0 -g and -O2, the
default `-fvir-cxx=only -fvir-cxx-skip-body`, no per-test flags): `vtables`
90%, `symbols` 82%, `static-storage` 79%, `definitions` 74%, `psabi` 72%
(these make the unit's symbols, initializer functions, guards, tables);
`values` 46%, `virtual-bases` 32%, `scopes` 31%, `expression` 30%,
`initialization` 27%, `typeinfo` 26%, `statements` 21%, `operators-and-calls`
18%, `member-pointers` 8%, `exceptions` 3%, `new-delete` 0%.  The last five
files' lines are reached only by the modes that still build a C body
(`-fvir-cxx=on|off`, ~100 tests name one, and the 47 data objects that take
the C initializer).  So the order is: first the producers of unit symbols
(`definitions`, `static-storage`, `vtables`, `psabi`, `typeinfo`) onto
`emit/`, then drop the C-body modes and delete the expression/statement files.

D4 step 3 (2026-12-13): the C-body modes are gone.  `-fvir-cxx=on|off` is
refused (`-fvir-cxx=only` and `-fvir-cxx-skip-body` are accepted and do
nothing: C++ is built as VIR from the analysis, with no C body, on every
target; Windows x64 C++ is therefore refused until its builder exists).
`cxx_vir`, `cxx_skip_body` and `direct_only()` are removed, the C body of
`definition_body`, thunks, deleting destructors and the variants after the
direct builder returned are deleted, and tests that named `on`/`off` run as
`only`.  Objects over `cxx/run` at -O0 -g and -O2 are identical but for
`implicit-move-converting`, which now drops the guard of a static after a
`return` as clang does (`define_static_locals` ports `unreached_static`).
Lost: -Wpsabi at call sites and in the definitions of templates, inline
functions and constructors (TODO.md; the diag test keeps the out-of-line
definition).  Next: delete what nothing calls any more in `lower/` (coverage:
`new-delete`, `exceptions`, most of `statements`, `expression`,
`operators-and-calls`).

U3 fallbacks, what is left (2026-12-13): with the C initializer made a refusal,
24 of cxx/run's 2867 programs fail (it is kept for now): 128-bit leaves that
are calls or arithmetic the standalone evaluator does not follow
(`int128-constant-array-initializer`, `int128-overflow`,
`static-member-specialization-before-definition`); 8 references bound to a
call, an indirection or a complex part, and `constinit-reference-binding`,
`constexpr-reference-own-initializer`; pointers `evaluated_pointer` refuses
(through a base or a downcast, `constexpr-subobject-address`, a reinterpret
of an integer, `over.ass-virtual`, `constant-member-pointer-through-base`,
`constexpr-member-pointer-classes`); `constexpr-source-location-object`,
`source-location-stored`, `constexpr-string-literal-table` and
`constexpr-empty-bases-of-members` (a string literal or a class with empty
bases as a leaf).  Done in this step: an object over 4096 bytes is data (all
zero bits: `.bss`, no bytes), a long double or `__float128` leaf the evaluator
computes, 128-bit integer leaves (`SemanticAnalysis::wide_integer_constant`),
and the evaluator reads a constexpr aggregate's 128-bit member right
(`value_tree` marked its high/low nodes constant with value 0).

U3 fallbacks, pointers (2026-12-13): `address_bytes` follows a derived-to-base
conversion (the base subobject's offset) and an integer cast to a pointer
(`expr.reinterpret.cast-static-integer-pointer`), which retires 5 programs:
19 of cxx/run still need the C initializer (`src/scripts/...` with the fallback made
a refusal): `constant-array-self-address`, `constexpr-address-of-extended-
temporary`, `constexpr-complex-part-reference`, `constexpr-downcast-array-
element`, `constexpr-empty-bases-of-members`, `constexpr-member-pointer-
classes`, `constexpr-reference-own-initializer`, `constexpr-reference-to-
element-of-extern-array-member`, `constexpr-source-location-object`,
`constexpr-static-references`, `constexpr-string-literal-table`,
`constexpr-subobject-address`, `constinit-reference-binding`,
`expr.const-reference-result-of-call`, `expr.const-reference-to-extern-member`,
`int128-constant-array-initializer`, `int128-overflow`, `source-location-stored`,
`static-member-specialization-before-definition`.  Tried: the evaluator's
`pointer_constant` never returns a pointer today (evaluate_value turns any
non-integer, non-float result into "unknown"), and a reference's value is a
`Lvalue` with no designator (`des=0`: a place in the evaluation's own
objects), so a reference bound through a conditional, an indirection or a call
needs the evaluator to name the static object and byte offset of a place
(entity + member/element path), not a syntactic walk.  Letting a Pointer
through gave wrong addends for subobjects (4 programs ran wrong), so it was
not kept.

U3 fallbacks, done (2026-12-13): no data object takes the C initializer any
more; `definition_body`'s `expression(x.definition)` is a refusal ("a constant
initializer that is not emitted as data").  What closed the last 19 of
cxx/run's 2867 programs: `SemanticAnalysis::constant_tree` (the evaluator's own
value tree of a variable, with `pointer_tree`/`reference_tree`'s address trees
and `value_tree`'s 128-bit nodes) as a second try for `RawObjectBuilder::build`;
`peel_address` (a pointer expression to its place and byte addend: elements,
base conversions both ways, an integer cast) shared by `address_bytes` and, for
an `Indirection` in a tree, `place_relocation`; places through `__real`/`__imag`,
base subobject members and conversions on lvalues; reference members as
addresses; a static reference's extended temporary and
`__builtin_source_location()`'s object as relocation targets
(`RawObjectTarget::Kind::ExtendedTemporary`, `SourceLocation`, made by
`raw_data_set`); `wide_integer_constant` evaluating the node whole (not through
`evaluate_value`, which answers unknown for a value its 64 bits do not hold).
Objects over cxx/run at -O0 -g and -O2 byte-identical to before, cxx-run
-O0123 11468, cxx-reuse, vcc-eh, cxx-thread, cxx-apple, cxx-mangle-unit,
vcc-stress, vir-shape, vcc-abi pass.  (Extended temporaries' data and template
parameter objects no longer call `expression()`: see the next paragraphs.)

Static locals without the C declaration (2026-12-13): `define_static_locals`
no longer lowers each static local's declaration as C (`declaration_items`: the
data's C initializer, the guarded initialization's statements, all discarded
but for their symbols).  `static_local_symbols` makes only the symbols the
direct builder uses: raw data for a constant initializer (`raw_object`, a label
address as a `RawObjectTarget::Kind::Label`), the guard and runtime calls and
the destroying functions (`static_destruction`, `guarded_static_symbols`)
for a guarded one.  Objects over cxx/run at -O0 -g and -O2 identical to before
but for two things: a static local with a destructor no longer has a stray line
row (as clang's) and a string literal is numbered one lower in
`expr.const-predefined-function-name`.  cxx-run -O0123 11468 and the harness
set pass.

The C-body lowering is deleted (2026-12-13): nothing called `expression()` any
more (a trap in it did not fire over cxx-run -O0123, vcc-eh, cxx-thread,
cxx-apple, cxx-mangle-unit, vcc-stress, cxx-sema), so a coverage run of every
cxx/run program at -O0 -g and -O2 (with each test's own flags) found the
functions of `lower/` that never execute, and they went: `expression`,
`statements` (but the label and asm records), `operators-and-calls`, `new-delete`
and most of `exceptions`, `initialization`, `values`, `scopes`, `member-pointers`,
`virtual-bases`, `static-storage`, `typeinfo`: `lower/` from 13294 to about 5700
lines.  What stayed in a live function's dead branch was cut by hand
(`asm_statement` has only the detached form, `each_element` only the
destruction loop, `temporary_data` is the extended temporaries' one path).
A variable length array's bound in the type table is a placeholder size node:
the direct builder evaluates the bound itself and nothing reads that one.
Objects identical to before (the two differences above), cxx-run -O0123 11468
and the harness set pass.  Left in `lower/`: the symbol and function-record
work the direct builder still asks for (definitions, symbols, vtables, typeinfo,
static storage, psabi), which is the next set to move into `emit/`.

`lower/` is gone (2026-12-13): the fourteen files that remained moved into
`emit/` (`git mv`, history kept), `lower-internal.h` is `emit/emit-internal.h`,
`lower.h` is `include/frontend/cplusplus/emit-unit.h`, `CLowering` is
`CEmitter` (namespace `cplusplus::emission`), `lower_translation_unit` is
`emit_translation_unit`.  They are still built as their own object set
(`cxxlower` in `src/CMakeLists.txt`: the files are not part of the unity
module) and still make C AST symbols for the direct builder; what is left to
move is that C AST itself.  Objects over cxx/run at -O0 -g and -O2 unchanged,
cxx-run -O0123 11468, cxx-reuse, vcc-eh, cxx-apple, cxx-mangle-unit,
vir-shape, cxx-sema --check, cxx-layering, cxx-syntax-audit pass.

C statements out of the static-storage code (2026-12-13): the functions that
start and finish a program's static data (`__cxx_global_var_init`, the array
destroyers, `__tls_init`, `_ZTH`/`_ZTW`, `_GLOBAL__sub_I_`) built C statements
(guard tests, `__cxa_atexit` calls) that nothing read: a trial with every
function body emptied passed all 11468 runs, and only `bench`-style object
comparison showed what does read one, the call statements of the functions
that call others (`calls_body`: the call graph decides which function that runs
once is inlined at -O2; without them `_GLOBAL__sub_I_` stopped inlining
`__cxx_global_var_init`).  So those bodies are now the calls alone, the lists of
initializers are function symbols, not statement nodes (`call_void`,
`called_by`, `guarded_by_thread`, `destruction`, `each_element` are gone),
`static_destruction` only declares the destructor and `__cxa_atexit`, and
`runtime_call` (a call node nobody read) is `runtime_symbol`, a declaration.
Objects as before (the six differences above), cxx-run -O0123 11468 and the
harness set pass.  The C node builders (`make`, `cast`, `assign`, ...) stay for
the function-record code in `definitions.cpp` (thunks, structor variants,
psabi, unwind functions), `typeinfo.cpp`, `vtables.cpp` and `virtual-bases.cpp`;
to cut them the call-graph information has to come from the direct builder.

The unwind and scope code is gone (2026-12-13): `definition_body` built, for
each parameter the callee destroys, a guard, an unwind function
(`.Lcxx_unwind`) and the C statements of its destructor call, none of which
anything read (the cleanup function's body is its parameter list, and nothing
refers to the function); it now only marks such a parameter's address taken.
`guard_object`, `guard_subobject`, `unwind_function`, `cleanup_body`,
`counted_loop`, `special_call`, the psabi constructor-call check and forty
unused members (`ScopeRecord`, `live`, `Collection`, `PartialArray`, the saved
argument state, ...) went with it: 497 lines.  Objects as before.  What still
builds C nodes is what the C code generator does read: the data initializers
(`raw_data_set`, the member-pointer and string-literal data, `wide_integer`),
the forwarding thunk of a complete constructor on Linux (Darwin's is built by
the direct builder; the same for Linux would change the object), the asm
operand stand-ins, the call statements of the start functions (`calls_body`),
and empty bodies that only carry the parameter list.  Those leave when the
direct builder takes the thunk, the data initializers move to the symbol
records, and the inliner gets its call graph from VIR.

The C node builders are gone but the asm records (2026-12-13): the complete
constructor's forwarding thunk is the direct builder's (no alias targets build
it from the same body, as Darwin's did); the data initializers are raw bytes
and relocations (`null_object_data` for the zero value with -1 at each data
member pointer, an extended temporary's reference is its address as a
relocation with a member offset, a 128-bit constant its bytes); the start
functions' call graph is one `AstNodeCalls` node (the callee symbols), which
the prepass reads as call edges and as the once-flags' references, weighing
what the call statements did, so `-O2` objects do not change.  `make`, `cast`,
`dereference`, `assign`, `address_of`, `truth` and the rest of the node
helpers are deleted.  Left in the C AST: empty block bodies that mark a
definition and carry the parameter list, the inline-asm operand records (the
code generator names registers by their type), and a weak guard's zero value.
The inliner still lives on the C AST's edges; moving the once and size
decisions onto VIR (PLAN-vir-inline.md) is what removes `AstNodeCalls`.

The once decision is VIR's (2026-12-13): `AstNodeCalls` is gone.  The call
edges and node weights it carried turned out to matter for nothing (objects
identical without them); the once flag did, and it now comes from the
directly built functions' VIR (`codegen_function_once_flags`: a symbol
constant is a reference, a call of it a call, an address-taken symbol is
never once).  Before, a static C++ function called from another directly
built function was never "called once", because those bodies had no C nodes;
only the start functions' callees were.  Now it is, as clang's
last-call-to-static bonus: up to 2000 instructions instead of 30.  25 more
`-O2` objects of `src/test/cxx/run` change (inlined static functions);
`src/test/cxx/apple/static-called-once.cpp` fails without it.  The size
decision of those functions was already `vir::inline_cost`.  The C-body walker
(C sources) keeps its AST sizes and recursion groups.

A weak guard's zero value is raw zero bytes now (2026-12-13), the last C
initializer node the emit code made.  What remains of the C AST is two
contracts with the code generator, not statement building: a function's empty
block body, which marks a definition and holds the parameter list and the
location (read by the prepass, debug info, tail-borrow and symbol naming, about
25 places that read `syms[s].body`), and the inline-asm records
(`ast_builder_asm`, an index into the code generator's asm table that VIR's
`asm` names).  Replacing them is a change to the code generator's interface
that the C front end shares: a symbol-level definition record (parameters,
location) and a unit asm table.

The definition record (2026-12-13): `ast_builder_symbol_define(c, s,
parameters, count, location)` makes a directly built function defined; the C
front end creates the block node that holds the parameter list and location
(the readers of `syms[s].body` are unchanged), so `emit/` builds no block,
statement or expression node any more and `block()`, `calls_body` and
`c_statement` are gone.  What `emit/` still makes of the C AST: the asm
records and their operand stand-in variables, and the `-Wpsabi` argument
stand-ins.  Dropping the block itself (readers of `body` moved to a symbol
record) is the next step if it is wanted.

The definition record is a record (2026-12-13): a function the C++ front end
builds as VIR has no body node.  `cc::FunctionDefinition` (parameters,
location, defined) is in `Sym` and `UnitSymbol`, `SymbolInfo` reports it
(`has_body`, `parameter_count`, `parameter`, `body_location`), and the readers
of a function's body in the code generator that run for such functions (the
prepass, debug info, `-Wpsabi`, musttail, `virbuild_params`, the prologue
location) read it there.  The per-function frame flags (`CodegenNodeFrameExposed`
and the rest) are `function_flags[symbol]`, no longer `node_flags` of the body
node.  The C walker's readers of `y->body` are for C sources and stay.

The asm records carry their operands' types (2026-12-13).  An inline asm
statement's operands were stand-in variables of the operand's type, each with
a fresh local symbol, so that the code generator could read a type from a
node.  `AstAsmOperand` now has a `type` for a record whose `expr` is 0
(`AstBuilderAsmOperand::type`), and the two VIR asm lowerings read it; the
emitter's asm statements, the one-instruction `machine_asm` and the thread
pointer read make no C nodes or symbols.  The x86 builtin stencils (`stencil`, `generic_stencil`) pass
`AstBuilderOperand`s (a type, or a constant's value) to
`ast_builder_x86_operands_call` / `ast_builder_x86_generic_operands`, which
make the stand-in nodes inside the C layer; the stencil operators
(`x64_operator_of`, `x64_stencil_operands`) still read that node, so a record
read by both the C walker and the direct path is what is left.

### Status after merging main, what is left (2026-12-13)

The branch carries main's MSVC work in `emit/` (`ms-exceptions.cpp`, throw
info, `exception_type_object`); what main added to the C-body lowering has no
place here (the Windows target has no C fallback).  cxx-sema's lowering count
went 1316 (main) to 1314 on the merge: three files were refused as "a constant
initializer that is not emitted as data" (a `constexpr std::nullptr_t`, a bool
ext-vector constant, an empty `const T[] = {}`) because the raw-object builder
did not know those; it does now (test `constant-data-nullptr-boolvector-empty`),
the count is 1317.  Left: the x86 stencil operators and the asm node read C
nodes inside the C layer (a record both walkers read is the way out, a dozen
reader functions, no behaviour change); `emit/` still makes C symbols and
types (U4/U5); speed unmeasured (the once limit 30 to 2000: no Stockfish in
the worktree); Windows x64 harnesses are paused and did not run on the merge.
