# WEBKIT track: PR #1587 (origin/cxx/webkit-wtf) and #1609 (origin/packages/webkit-jsc)

Reviewed tip: origin/cxx/webkit-wtf = caf5186186.  The branch moved while this review ran: it now ends in
"Merge main into #1587: sema2 is the default for C++20" (parents 03a9b41b0d and main c08a8e4ac0), so the
merge base with main is c08a8e4ac0, the review worktree's commit.  Diff against main: 248 files,
+7405/-992; outside src/test about +3400/-990.  File:line below are in origin/cxx/webkit-wtf at caf5186186
(`git show origin/cxx/webkit-wtf:PATH`).  Nothing was built or run.

Method, honestly: every commit message read; the net diff against main read by file (all of codegen, vlink,
driver, assembler, parser, sema2, vir-build, emit; of sema/ the changed lines of the larger files, see the
commit log); 5b20cf6fe1, 7e99cac721, 2e24de563d, 3fe75cbb92, 61c0b910b4 and the merge's message read as
commits.  The three big mixed commits were read through the net diff per file, not hunk by hunk per commit.
One slip: I ran `git merge-tree --write-tree` once to test the merge; it writes loose objects into the
object store (no ref, index or worktree change).

## Answers to the track's questions

### Which analysis got the work
The old one.  Lines changed against main outside tests: `sema/` +2069/-551 in 50 files, `sema.h` +156,
`abi/itanium/mangling` (the old analysis's mangler) +307/-58, `vir-build/` +217/-94, `emit/` +101/-29;
`sema2/` +62/-9 in 14 files.  WebKit's CMake asks for C++23 and the port sets no `-std`, no `-g`, Linux
target: on main (`driver/job.cpp:146 uses_sema2`) that is sema2.  So after the merge of main none of the
sema1 work is on the path the port compiles with, unless the port passes `-fno-sema2` (it does not).

Feature by feature (evidence: 2e24de563d, the merge commit's message, TODO.md R24-133, the `-fno-sema2`
flags the merge added to tests):

| Feature | Where | Shared code |
|---|---|---|
| psABI merge for small classes with vectors (5b20cf6fe1), `unnamed()` | `codegen/gen/passing-rules.cpp`, the one classifier both ask | yes; but `unnamed()` is called by sema1 only (WK-9) |
| `<1 x double>` is MEMORY, wide/`__int128` lanes when flattening a class | both: `vir-build/layout.cpp:567-600` and `sema2/lower/objects.cpp:73-96` | no (WK-1) |
| static member initializers on demand | sema1 new; sema2 had it (`rules/template/instantiation.cpp:3167 deferred`, `Context::define_initializer`) | no |
| lambda-declarator without parentheses, captures in its noexcept-specifier, `decltype((x))` | both, same day (sema1 `id-expression.cpp:420 parenthesized_decltype_operand`, sema2 `LambdaBody::in_specifiers` + `context.parenthesized_decltype`) | no |
| member named without an object: access in the naming class | both, same day (sema1 `class-specifier.cpp:2795`, sema2 `expression.cpp:438 accessible_found`) | no |
| overload set as argument of a converting constructor | both, same day (sema1 `function-address.cpp:882`, sema2 one line in `overloaded-address.h:28`) | no |
| `clang::suppress`, `gsl::suppress` | both (sema1: two name lists in `attribute-specifier.cpp:34,82`; sema2: a row in `attributes.cpp:249`) | no |
| mangling: dependent `__type_pack_element` as one pack, abi_tag of a dependent specialization | both manglers (`abi/itanium/mangling/types.cpp`, `sema2/lower/mangling.cpp:1118`, `storage/model.cpp:1482`) | the writer/terminals only |
| `__type_pack_element<I, T...>` a non-deduced context | sema2 only (merge commit, `argument-deduction.cpp:1287`) | |
| CTAD (no initializer, braced list, own pack, copy candidate, in for-range), guide default arguments, later declaration's template parameters, packs unordered, vector_size/mode on a member declarator, destroying delete choice by size/alignment, consteval in default arguments, zero-bound array new, abbreviated member templates, noescape/preferred_type, using-declaration hiding, `u({a})` in a mem-initializer, ... (about 100 new cxx/run programs) | sema1 new; sema2 already compiles them (65 rows added to `sema2/programs.tsv` with only the four sema2 changes above) | no |
| `__PRETTY_FUNCTION__` as clang prints it (+560 lines, `sema/ext/clang/predefined-names.cpp`), 16-byte atomics through libatomic, `__builtin_bit_cast` of member pointers, temporary extended through a member/element, inherited destroying delete's size, `sizeof(Z::x)`, arm64 class of a 32-byte vector | sema1 only; sema2 wrong or refusing: 13 tests pinned to `-fno-sema2`, TODO R24-133 | no |
| parser: `sizeof(A::x)` left to analysis, ignored attributes before a type name, attribute in a new-type-id | parser, shared | yes; the analysis half of `sizeof(A::x)` exists in sema1 only |
| assembler aliases, PCH recipe, vlink TLS and -static | shared tools | n/a |

2e24de563d does not re-implement #1587 in sema2: it is four small rules.  The second implementation of
most of #1587 already existed in sema2; the real gap is the last-but-two row.

### Static member initializers on demand (sema1)
- State: `Entity::initializer_deferred` (a bit) and, while it is set, `Entity::value` reused as the index
  into `SemanticAnalysis::deferred_static_initializers` (`sema.h:1323`, `:10936-10948`;
  `instantiation.cpp:1756-1783`).  The record keeps scope, defining class, declarator, declaration,
  initializer, `class_instantiating`, access.  Owned by the analysis object, append-only, cloned by
  `share_from` (`entities.cpp:648`).
- Deferred when: an inline or (C++17) constexpr static member of an implicit class instantiation, not of a
  placeholder type, not constexpr of a non-literal type, not under explicit instantiation.
- Forced: at a name in an evaluated context (`id-expression.cpp:475`, `:1321`), for an array of unknown
  bound also unevaluated, in a default argument; by the constant evaluator through `static_member_read`
  and a re-run of the whole evaluation (`constant-evaluation.cpp:1826-1834`); by explicit instantiation of
  the class or member (`specializations.cpp:2691`, `:3165`); by structured bindings' `tuple_size::value`.
  Never at end of TU, which is right ([temp.inst]/3).
- Re-entry: the bit is cleared and the record copied by value before the initializer is analysed
  (`instantiation.cpp:1793-1796`), so A's initializer naming B is plain recursion and A naming itself
  finds an undefined, not-usable member instead of looping.  Depth: each level goes through
  `enter_instantiation` (`instantiation_depth++`) and `expression()`'s stack guard; bounded.
- Failed trial: `diagnostics.suppressed` and `substituting` are forced to 0 around the initializer
  (`:1811-1813`), so an error is reported once, hard, even inside a substitution: clang's behaviour.  The
  member stays "defined" without a value; `definition_failures++`.
- Existing mechanism: the function right above, `define_member_enumeration` (`instantiation.cpp:1695-1750`,
  `deferred_member_enums`), is the same frame; a third one is `postponed_bodies`/`define_waiting_members`
  for out-of-class definitions.  The new code copies the enumeration's frame instead of sharing it (WK-2).

### "Less stack per nested instantiation" (7e99cac721)
It gives back what this PR itself added: `member_declarator` got the mode/vector_size locals in 40f520137a,
`target_expression` the converting-constructor locals in 48f0ecb34b.  Result per the message: 16704 bytes
a level under ASan against main's 16736, so no real reduction.  Depth is bounded and checked
(`instantiation.cpp:540 instantiations_too_deep`: 1024 levels or `port::stack_guard_low()`), so the failure
was a clean refusal, not a crash.  The split is not pinned (WK-12).

### Project-specific code
None found: no WebKit/WTF/JSC/bmalloc/SIMDe name, path or shape in the added compiler lines (grep of the
diff; one comment names BCRASH).  The port has no source patch; it deletes WebKit's `FindICU.cmake` (a
build-system workaround, not a compiler gap) and turns header maps off.

### Classification (5b20cf6fe1)
Not a new classifier: it extends `codegen/gen/passing-rules.cpp`, the table 33fca422d5 made the single
owner the day before.  Main's 3b93436f70 the same day did not touch that file (it changed how 8-byte
vectors are computed and stored in the x64 lowering); the two agree (an 8-byte vector eightbyte is
`VirClassF64`, the low half of an xmm register in both) and main is already merged in without a conflict
there.  I checked `sysv_vector_eightbytes` (`:149-190`) against the psABI merge by hand for unions of a
16-byte vector with int, double, double[2] and for vector+scalar classes: consistent with clang's
post-merge rules.

### Merge risk
Low for text: main is merged in at c08a8e4ac0; of the 5 commits main has since, only `programs.tsv` and
`doc/CODEGEN-miscompiles.md` overlap, and a trial merge is clean.  The risk is semantic: WK-3, WK-4.

## Findings

### DUPLICATION

**WK-1 (medium) The vector rules of a class's fields are written in both flatteners, and differ.**
304ba043d4, caf5186186.  `src/frontend/cplusplus/vir-build/layout.cpp:567-600` and
`src/frontend/cplusplus/sema2/lower/objects.cpp:73-96`.  Both turn a vector member into `gen::Field`
(`<1 x double>` is MEMORY on SysV, `__int128` lanes over 16 bytes MEMORY, 32/64-byte vectors on x86-64,
half lanes).  The PR added the rules to sema1 and the merge added the `<1 x double>` rule to sema2 with the
same comment.  They already disagree: sema1 takes a 32/64-byte vector only at `base == 0 &&
align_of(t) == size` and gives arm64 vectors over 16 bytes `.memory = true`; sema2 takes any 32/64-byte one
and returns false on arm64 (hence the pinned `asm-shape/a64-class-of-vectors`).  Harm: the next ABI fix
lands in one and not the other, and the front ends pass the same class differently.  Fix: one function in
`codegen/gen` from (target, vector size, align, lane kind, offset) to `Field`, next to
`PassingRules::vector`, which already takes a `VectorShape`.  CONFIRMED by reading.

**WK-2 (low) A third copy of "analyse a member of an instantiated class later".**  304ba043d4.
`sema/instantiation.cpp:1789-1823` (`define_static_member`) repeats `define_member_enumeration`
(`:1695-1726`): the same saved fields (`scope`, `defining_class`, `declaration`, `class_instantiating`,
`access`), the same `enter_instantiation` / set `defining_class` / set `declaration_access` /
`ScopedValue class_instantiating` / `leave_instantiation` / `use_ill_formed` sequence.  They differ in one
way that looks accidental: only the new one clears `diagnostics.suppressed` and `substituting`.  Fix: one
record type and one "analyse as the class instantiation saw it" helper taking a callback-free body (two
call sites).  sema1 is to be removed, so only worth it if sema1 lives on.  CONFIRMED.

**WK-3 (low) A third predicate-name alias in the x86 assembler.**  cf5eb4ebd3.
`arch/x64/as/asm.cpp:1625-1657` (`x64_float_compare_alias`, 32 names) beside `sse.cpp:719` (`cmpXXps`, the
first 8 of the same names) and `avx.cpp:3767` (`x64_compare_alias`, vpcmp).  The new one also sits in the
dispatcher and runs in front of every instruction instead of in `avx.cpp` with its family.  Fix: one
predicate table, the VEX alias in `x64_i_avx`.  CONFIRMED.

### ARCHITECTURE

**WK-4 (high) The PR's work is not on the path its own target compiles with.**  All sema commits;
caf5186186; `src/driver/job.cpp:146`.  After the merge of main, C++20 and later go to sema2; WebKit is
C++23.  About 3,000 changed lines of sema1/vir-build/emit/old mangler are reached only with `-fno-sema2`
or `-std` below C++20, and sema1 is scheduled for removal (PLAN-sema2-migration.md "Switching").  What
sema2 lacks of it is known (TODO R24-133) but includes things JavaScriptCore needs to compile or to be
right: `__builtin_bit_cast` of pointers to member functions (not analysed), `__PRETTY_FUNCTION__` text
(WTF parses it in constant expressions), temporaries extended through a member (wrong code), the inherited
destroying delete's size (wrong code).  The statement "jsc compiles with vcc alone and runs, every JIT
tier" (48f0ecb34b) was established with sema1 and is unverified for the default.  Smallest fix: decide
before merging: either the port passes `-fno-sema2` (and says so), or R24-133 is closed in sema2 first and
the 13 pins go; do not put more WebKit fixes into sema1.  CONFIRMED by reading (that jsc fails under sema2:
SUSPECTED, settle by building the port on the merged branch).

**WK-5 (medium) 13 tests pinned to the old analysis are an exception list by another name.**  caf5186186.
`src/test/cxx/run/{atomic-sixteen-bytes,bit-cast-member-pointer,class.temporary-subobject-extends-whole,
destroying-delete-inherited,generic-lambda-pretty-function,pretty-function-*(6),
sizeof-member-of-opaque-alias}.cpp`, `src/test/asm-shape/a64-class-of-vectors.cpp` carry `-fno-sema2`.
Two of them are wrong code in the default analysis.  The house rule is no known-failure rows; here the row
is a flag in the test.  KNOWN (R24-133 lists them and its validation is "these tests without their
`-fno-sema2`"); reported because a wrong-code bug in the default path is hidden from the default run.

**WK-6 (medium) `__PRETTY_FUNCTION__` is spelled from tokens by adjacency, and falls back silently.**
304ba043d4, 48f0ecb34b, ace3666bf8, 3fe75cbb92.  `sema/ext/clang/predefined-names.cpp` (+561):
`argument_named` (`:619`), `enclosing_parameters` (`:1093-1222`), `declares_pack`, `written_return`:
decisions such as "is this a pack", "is the type spelled around the declarator", "is the parameter const"
are made with `spelled_token(a, t, "const")`, `{"*", "&", "&&", "[", "("}` and neighbours of `<` `,` `>`,
not from the declared types.  `keep_pretty_function` (`:1749-1760`) then tries twice, and the second try
(`pretty_as_written`) prints the parameters as written: text that is knowingly not clang's, with no
diagnostic ("printed as written now, never refused").  Harm: code that parses the string at compile time
(WTF's type and enumerator names) gets a different answer silently, where the tree's rule is a refusal
with the reason.  It is in sema1 only; sema2 prints yet another text.  Fix: do it once, in sema2, from the
model (it has the written parameter types); keep a refusal or a note for the fallback.  CONFIRMED.

**WK-7 (medium) The parser now leaves `sizeof(A::x)` to analysis, and only sema1 has the other half.**
48f0ecb34b.  `parser/declaration/ambiguity-resolution.cpp:161-170` (shared parser) makes a lone
qualified-id in `sizeof`/`alignof` an expression when the name cannot be classified;
`sema/expression/unary-expression.cpp parenthesized_type_name` takes the type for it.  sema2 has no such
step (R24-133: "not analysed").  Harm: for the default analysis a refusal of the parser became a
construct sema2 must special-case; until then it fails differently.  KNOWN in part.  CONFIRMED.

**WK-8 (low) `noescape` is found by scanning tokens, gated by a unit-wide counter.**  984a622b83,
304ba043d4.  `sema/declaration/parameter-declaration-clause.cpp:45-57` (`names_noescape`: any identifier
spelled `noescape`), `sema/expression/id-expression.cpp:541-548`: once any parameter of the unit had
noescape (`noescape_parameters`), every function named other than as a callee has its whole first
declaration scanned (a definition: its body too) and is refused if the word occurs anywhere, a local
variable or a nested lambda's parameter included.  Harm: false refusals ("the type of a function with a
noescape parameter") and an O(tokens of the declaration) scan per function reference in every WebKit TU.
Fix: record the attribute on the parameter where `parameter_declaration` already sees it, and carry one
bit on the function entity.  CONFIRMED (cost and false positives by reading; not measured).

**WK-9 (medium, SUSPECTED wrong code) `PassingRules::unnamed` is in the shared classifier but only sema1
calls it.**  304ba043d4.  `codegen/gen/passing-rules.cpp:251`; callers `vir-build/calls.cpp:87`,
`vir-build/atomic-builtins.cpp:36`.  SysV: a 256/512-bit vector register argument through `...` goes in
memory.  `sema2/lower/objects.cpp:250-263` (`AbiSignature::add`) passes `passed.passing` with the unnamed
flag and nothing else, and `arch/x64/vir/calling-convention.cpp` has no rule for unnamed groups.  Harm, if
sema2 does not refuse the case elsewhere: a class of one `__m256` passed to a variadic function in ymm0
while the callee's `va_arg` reads the overflow area.  Settle: `-mavx`, `void f(int, ...)` called with
`struct { __m256 v; }`, sema2 against clang.  Fix: apply it in `Signature::parameter(p, unnamed)`
(`codegen/gen/function-builder.cpp:172`), which both front ends go through.

**WK-10 (low) Type-dependence in an instantiation is guessed from syntax.**  304ba043d4.
`sema/declaration/decltype-specifier.cpp:316-440` (`specifiers_name_argument`, `names_template_argument`:
lookups by token, `depth >= 8` gives false, "false also where it is not known"), used by
`postfix-expression.cpp:2691-2697` to decide whether a call may find a later-declared function.  A wrong
guess rejects valid code or accepts invalid.  This is sema1's model (it re-analyses tokens); sema2 has
the fact.  KNOWN as the reason for sema2; reported so it is not ported.

### OWNERSHIP

**WK-11 (low) `Entity::value` is an index while `initializer_deferred` is set.**  304ba043d4.
`sema/instantiation.cpp:1770-1771`, `sema.h:1320-1323`.  The constant value field of a variable holds an
index into `deferred_static_initializers`; safety rests on every reader testing `usable` (set to Unknown)
first.  The two readers I checked do (`constant-evaluation.cpp:3272`, `:4697`).  A reader that tests
`constexpr_` and then `value` would read the index as the member's value.  SUSPECTED only as a hazard, no
bad reader found.

**WK-13 (low, SUSPECTED) `static_member_read` is one slot shared by nested constant evaluations.**
304ba043d4.  `sema/expression/constant-evaluation.cpp:1826-1834`.  `evaluate_constant` clears it on entry;
an evaluation started inside another (a function body instantiated during the outer evaluation) clears
the outer's pending member, and the outer then reports "not constant" instead of defining the member and
retrying.  Only reachable from an unevaluated operand (evaluated names force at the name).  Settle: a
`sizeof(char[f<T>() + C<T>::v])` shaped test.  Fix: save and restore it with `ScopedValue` like its
neighbours.

(The emitter's `static_owner`/`static_root`/`static_temporaries`, set and cleared by hand on main, became
`ScopedValue` in `emit/initialization.cpp:80-84, 161-165`: an improvement.)

### PERF

**WK-14 (low) A deferred member read in a constant expression re-runs the whole evaluation.**
`constant-evaluation.cpp:1827-1833`: k deferred members read in one expression cost k+1 evaluations.  k
is 1 or 2 in practice; only unevaluated operands reach it.  CONFIRMED, no action unless a profile shows it.

(WK-8's scan is the other compile-time item.  `mark_needed` now loops over `temporary_references`
(`semantic-tree.cpp:111`) on every call; the array is empty outside ill-formed programs, so nothing.)

### MEMORY

**WK-12 (medium) The stack fix is not pinned, and gives nothing back.**  7e99cac721.
`sema/class/class-specifier.cpp:3771` (`member_declarator_attributes`),
`sema/overload/function-address.cpp:882, 900` (`converting_function_type`, `function_target_expression`).
The functions were split so that rare locals leave the recursive frames, but none is `VNOINLINE`
(`host/attributes.h:9`; sema uses it 8 times), each has one caller, and the module is a unity TU: the
optimizer may fold them back and the 1000-level test fails again with the next unrelated local.  The
measured frame is unchanged against main (16704 vs 16736 bytes a level under ASan), about 17 MB for the
1024 levels the limit allows.  `define_static_member` adds an `InstantiationContext` to the same recursion.
Fix: `VNOINLINE` on the three, and a number in the test or the plan for the frame per level.  CONFIRMED
(that the compiler inlines them today: not checked, no build).

**WK-15 (low) `deferred_static_initializers` only grows.**  `sema.h:10936-10943`: one record (about 40-56
bytes) per inline/constexpr static member of every implicitly instantiated class, kept after it is
defined.  With library traits that is tens of thousands of records a TU: a few MB at most, against the
initializers no longer analysed.  CONFIRMED, acceptable.

### CORRECTNESS (tripped over)

- WK-9 above (variadic wide vectors under sema2), SUSPECTED.
- R24-133's two wrong-code items are in the default analysis and reachable from WebKit sources: KNOWN.
- No defect found in the vlink TLS rewrite (`arch/x64/ld/relocation.cpp:483-495`: bytes and displacement
  match lld's relaxTlsGdToIe; `-shared` is handled before the switch, `:255-271`), in `-static` with a
  shared object (`ld/input-load.cpp:34-38`, the flag carried through input scripts in `dso.cpp:403-408`),
  in the PCH recipe (`driver/pch.cpp:193-206`; an option whose value holds a newline is dropped whole,
  silently), or in the assembler aliases.

## #1609 (packages/webkit-jsc)

- Its first 17 commits are #1587's first 17 under other hashes, on an older base (c54ba3f802, 16:55, before
  sema2 became the default: `job.cpp` there has no `uses_sema2`).  Merging both as they are applies the
  same changes twice; #1609 should be 61c0b910b4 alone on top of #1587.
- It lacks from #1587: ace3666bf8 (review: on-demand statics not forced by unevaluated operands, naming
  class, constant temporaries), 7e99cac721 (the i32 memory order that VIR's verifier refuses for 16-byte
  atomics), 1564b97c0e, 08799df73a, c5aca39a05, 2e24de563d and 7e15295a29 (sema2), 3fe75cbb92 (`u({a})`
  left a member unwritten: "jsc aborted in two of its stress tests"), and both merges of main.
- 61c0b910b4 itself: no source patches, no `-std`, no `-fno-sema2`; the install test is one `jsc -e`
  expression, which would not have caught the 3fe75cbb92 miscompile.  `packages/vcc-toolchain.cmake` now
  sets `CMAKE_SYSTEM_PROCESSOR` for every port (reasonable, not WebKit-specific).  A ruby port (configure
  and make of Ruby 4.0.9 with the host triplet's compiler) is added as a host tool: a large build for a
  generator; fine, but it is one more project in `packages/tests.cmake`'s chain.
- WK-16 (medium, ARCHITECTURE): the port's claim was validated with sema1; rebased onto main it compiles
  JavaScriptCore with sema2, where R24-133 says it will not all compile.  See WK-4.

## Commit log

| Commit | Verdict |
|---|---|
| 5b20cf6fe1 codegen: psABI merge | read in full; ok (shared classifier); WK-1 for the flatteners |
| 40f520137a vector_size/mode of a member's declarator | net diff read; ok; frame growth undone by 7e99cac721 (WK-12) |
| 6ecae6c902 clang::suppress | net diff read; ok |
| f4f347d907 partial specializations with a pack each | only skimmed |
| 984a622b83 noescape, preferred_type | net diff read; WK-8 (after 304ba043d4's change) |
| 95d5e8379a what WTF headers need | only skimmed (net diff of its larger files) |
| 88a3d68367 the last WTF sources | only skimmed (net diff of its larger files) |
| 80e91aee2a deduction guide's trailing defaults | only skimmed |
| 74262706fb later declaration's template parameters | net diff read (`set_template_of_parameters`); ok |
| 3dd26dc696 destroying delete inherited | net diff read; ok; sema2 lacks it (WK-5) |
| ede5af7d94 member initializers of JSC headers | only skimmed |
| cf5eb4ebd3 assembler aliases | read in full; WK-3 |
| b717a9f230 PCH separate value | read in full; ok |
| 304ba043d4 static members on demand, JSC | net diff by file: instantiation, class-specifier, id-expression, constant-evaluation, specializations, layout, passing-rules, decltype-specifier read; rest skimmed; WK-1, WK-2, WK-8, WK-9, WK-10, WK-11, WK-13, WK-14, WK-15 |
| ce745523c3 vlink TLS GD in an executable | read in full; ok |
| 48f0ecb34b 16-byte atomics, CTAD, rest of JSC | net diff by file: atomic-builtins, postfix-expression, predefined-names, parser, type-traits read; rest skimmed; WK-4, WK-6, WK-7 |
| dc4d75074b vlink -static with a shared object | read in full; ok |
| ace3666bf8 review of #1587 | net diff: member-access, id-expression, raw-object, initialization, declarations read; rest skimmed; ok |
| 7e99cac721 libatomic order, less stack | read in full; WK-12 |
| 1564b97c0e test only | not read (test) |
| 08799df73a recheck of #1587 | net diff read for vir-build/emit/access; rest skimmed; ok |
| c5aca39a05 using-declaration through a private base | net diff read (access functions); ok |
| 2e24de563d sema2: what the new programs need | read in full; ok; superseded in part by the merge's resolution |
| 7e15295a29 programs.tsv | not read (data) |
| 3fe75cbb92 braces in a mem-initializer, second review | read in full; WK-6 (the silent fallback) |
| 03a9b41b0d, caf5186186 merges of main | message read, net sema2 diff read; WK-4, WK-5 |
| 61c0b910b4 (#1609) vcpkg port | read in full; WK-16 |
