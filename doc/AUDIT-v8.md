# V8 compiled by vcc: audit (2026-12-01)

What is left before vcc's C++ front end compiles all of V8's d8, ranked by
TUs.  Harnesses (AGENTS.md): `bench/v8/run.py` (each TU, failures grouped by
first error), `bench/v8/roots.py` (each TU's root failures, below) and
`bench/v8/link.py` (d8 with vcc's objects, against clang's d8).

## Setup

V8 15.9.135, `work/v8-root/v8/out/clang`: x64 release, V8's own libc++
(`use_custom_libcxx=true`), `v8_monolithic`, no ICU or Temporal (the args are
in `run.py`'s header).  d8 has 2221 TUs (2079 C++); vpp compiles each with
the build's command line.  `run.py -j 8`: about 4 minutes; `roots.py -j 6`:
about 15.

## Results on #874 (`fb0f592a2`) and `v8-next`

- On #874 (`fb0f592a2`): **2056 of 2221 TUs compile; 165 fail** (the 71-TU
  turboshaft cluster, 37-TU `wasm-engine.h` cluster, 20-TU `maglev-ir.h`
  cluster, and most of the mangler cluster were already resolved).
- On `v8-next` (stacked on #874, rebased on `main`): **2099 of 2221 TUs compile;
  122 fail** (+43 TUs).  Cleared clusters: `[class.copy.assign]` (13 TUs:
  hiding base `operator=` behind implicit copy assignment and probing
  braced-init-list viability), `[class.mem]` `persistent-map.h:200` (6 TUs:
  completing out-of-class member classes for non-static data members),
  `[basic.lookup.qual]` `maglev-reducer.h:1434` (6 TUs: deferring
  out-of-class member templates of undefined member classes),
  `[temp.arg.nontype]` (6 TUs: SFINAE on pointer-to-member template
  argument mismatch), `FunctionRef` mangling (7 TUs: class template arguments
  in `requires`-clauses), `[expr.const]` pointer-to-member equality (4 TUs),
  `[temp.alias]` cv-qualified alias templates in nested-name-specifiers
  (3 TUs), `[temp.names]` missing member template-id in `requires` (3 TUs),
  `[temp.deduct.type]` non-deduced trailing pack + undeduced non-pack in
  funcaddr deduction (4 TUs), `[over.over]` parenthesized member callees
  (3 TUs), `[temp.param]` trailing empty pack in bare type-constraint (2 TUs),
  `[namespace.udir]` `lookup_horizon` for `using-directive`s (4 TUs),
  `[ext.gnu]` `retain`/`optnone` attributes (2 TUs), `[expr.delete]`
  cv-overloaded conversion to same pointer type (2 TUs),
  `[over.match.oper]` preferring non-reversed candidate on reversed operator
  ambiguity (2 TUs), `[class.copy.elision]` implicit move return with
  implicitly-declared move constructor (`cordz_info.cc`), `[ext.gnu]`
  `noinline`/`always_inline`/`weak` on namespace-qualified functions
  (`stacktrace.cc`), `[dcl.spec.auto]` deduced return type on literal
  operators (`ieee754.cc`), `[class.access.base]` non-public base conversion
  from nested/derived classes (`wasm-in-js-inlining-phase.cc`),
  `[expr.new]` default-initialized multidimensional scalar array `new`
  (`absl/crc/internal/crc.cc`), `[temp.constr.decl]` CRTP member
  `requires`-clause while derived argument is incomplete (6 heap TUs), and
  `[expr.reinterpret.cast]` enumeration-to-pointer cast (2 heap TUs).

## Results on main (10bd3d10c)

**1903 of 2221 TUs compile; 318 fail.**  Sema is the main front: of the 318,
about 45 fail in code generation (the mangler), the rest in analysis.

An earlier draft of this audit measured an old base (17e9861ee, two days
behind main) and found 224/2099; its blockers (pack indexing in libc++'s
`<tuple>`, defaulted `<=>`, attributes, abseil's parser cases, the
fundamental type_infos) all compile on main.

### Failures by first error (run.py)

| TUs | first error | where | area |
|---:|---|---|---|
| 53 | [dcl.spec.auto] a defined function whose placeholder type is not deduced (its body was not analysed), `placeholder-type-specifier.cpp:1016` | `src/compiler/turboshaft/operations.h:3335` (`LoadOp::operator<` using `auto options()`) | sema; cause below |
| 37 | [expr.eq] converted operands of no comparable type | `src/wasm/wasm-engine.h:97` | sema |
| 20 | declaration kept as tokens | `src/maglev/maglev-ir.h:11579` | parser |
| about 45 | the mangler has no rule for a construct (`checked_cast` 15, `IsValueInRangeForNumericType` 14, `hash_value` 10, `FunctionRef`'s constructor 3, `Module::TransitionStatus` 2, `operator<<` with `kSimd128Size` 1) | `src/base/numerics/safe_conversions*.h`, `src/base/hashing.h:307`, ... | codegen (mangling) |
| 11 | [over.match] no viable function | `src/base/contextual.h:40` | sema |
| 6 | [over.over] a qualified overloaded function name without a call, `id-expression.cpp:1257` | `macro-assembler-shared-ia32-x64.h:330`, ... | sema |
| 6 | [basic.lookup.elab] base-of trait on a class whose entity is not a class, `class-traits.cpp:331` | libc++ `is_base_of.h:26` | sema |
| 5 | [conv] an enumeration converted to a type that is not fundamental, `standard-conversions.cpp:889` | libc++ `is_assignable.h:23` | sema |
| 5 | [enum.udecl] using-enum names conflicting with another enumeration's | `src/regexp/regexp-bytecodes-inl.h:302` | sema (clang accepts it) |
| 4 | [expr.const] evaluator met L2406 (binary) | `include/cppgc/internal/name-trait.h:39` | constant evaluation |
| 4 | [bit.cast] `__builtin_bit_cast` of this type | libc++ `bit_cast.h:35` | sema |
| 3 | [expr.const] evaluator met L1673 | libc++ `function.h:381` | constant evaluation |
| 3 | [class.abstract] a return type that is an abstract class | libc++ `declval.h:26` | sema |
| 3 | [over.match] no viable function | `src/wasm/constant-expression-interface.h:43` | sema |
| about 25 | one or two TUs each: [namespace.udir], [temp.inst], [class.copy.assign], [basic.lookup.elab], [dcl.init.aggr], [class.temporary], [ext.gnu] `optnone`/`retain`, ... | | |

### Root failures (roots.py)

A first error is often a consequence: a declaration the front end refuses or
keeps as tokens makes every later use fail.  `roots.py` asks the front end
(`-fsyntax-only -fcxx-dump=unsupported,analysis`) for every declaration kept
as tokens and every construct without rules that no other failure explains
(no `held=`).  A root in a member body nobody uses does not stop a TU (988
TUs contain the refusal at libc++ `reverse_iterator.h:177` and most of them
compile), so read the counts together with run.py's.

The roots in the TUs that include turboshaft's `operations.h` (the 53-TU
group above and the 11 at `contextual.h`, about 71 TUs) are type traits
the front end cannot answer for V8's operation classes, and what follows
from them:

| TUs | root |
|---:|---|
| 81 / 71 | [ext.clang] `__is_trivially_destructible` / `__is_trivially_copyable` with no answer for this type, `ext/clang/type-traits.cpp:741` |
| 72 | [meta.rel] a base-of trait with a derived class that has no size, `class-traits.cpp:361` (`src/codegen/tnode.h:221`) |
| 71 | then: classes `Kind` and `LoadKind` unknown (`operations.h:3730`, `10192`), casts and `new` of classes not analysed (`operations.h:1195`, `1243`), ADL in `src/base/hashing.h:313` |
| 58 | [dcl.type.class.deduct] CTAD for a template argument, `template-argument.cpp:1441` (`turboshaft/phase.h:139`), then `GraphComponent` and its siblings unknown |
| 54 | [class.copy.ctor] a copy of bytes into a base class with tail padding, `constructor.cpp:2511` (`turboshaft/snapshot-table.h:59`) |
| 31 | not parsed: `src/maglev/maglev-ir.h:11579` |
| 940 | [expr.add] pointer arithmetic on an incomplete pointee, libc++ `vector.h:760`, 767 (in bodies not used: most of these TUs compile) |

## Does what compiles work?

`bench/v8/link.py` (on main) links mksnapshot and d8 with vcc's objects and
compares the snapshot, a smoke script and mjsunit samples with clang's d8.
This audit did that only with the old base's 222 objects (zlib, libc++abi,
some of abseil): the smoke output and the status of 968 mjsunit tests
(every tenth) were the same as clang's.  It should now be rerun with main's
1903 objects.

## Bugs found

1. **Fixed in this PR: heap-use-after-free in `nested_name_specifier`**
   (`basic/name-lookup.cpp`): a reference into `type_table` was kept across
   `require_complete`, which can grow the table.  It segfaulted on
   `highway/src/hwy/abort.cc` in about one run in three (it depends on
   ASLR); ASan pointed at it.  148 sampled V8 TUs ran clean under ASan.
2. Fixed on main in parallel: `--target=x86_64-unknown-linux-gnu` lost the
   host's system include directories (5015cae91), and libc++abi's
   `private_typeinfo.cpp` now gets the fundamental type_infos (77, as clang).

## Next steps (sema first)

1. The type traits on turboshaft's operation classes (`__is_trivially_*`,
   `__is_base_of`): about 71 TUs, the largest cluster.
2. [expr.eq] at `wasm-engine.h:97` (37 TUs) and `maglev-ir.h:11579`, kept as
   tokens (20 TUs).
3. CTAD in a template argument (`phase.h:139`) and the tail-padding copy
   (`snapshot-table.h:59`).
4. The small groups, then the mangler groups (about 45 TUs).
5. Rerun `run.py`, `roots.py` and `link.py --mjsunit 10` after each.
