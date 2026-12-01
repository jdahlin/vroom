# V8 compiled by vcc: audit (2026-12-01)

What it takes for vcc's C++ front end to compile V8, ranked by how many
translation units each fix unblocks, with the bugs this audit found.
Harnesses: `bench/v8/run.py` (per TU, first error), `bench/v8/roots.py`
(the root failures below) and `bench/v8/link.py` (d8 with vcc's objects),
in AGENTS.md.

## Setup

- V8 `6a3ab15f` (2026-11-09), `work/v8-root/v8/out/clang`: GN, x64 release,
  `is_clang`, V8's own clang 23 (`work/v8-root/toolchain`) and its bundled
  libc++ (`use_custom_libcxx=true`), `v8_monolithic`, `symbol_level=0`, no
  ICU, no Temporal, sandbox on.  Built once by ninja (`d8`), which produces
  the generated sources (torque, `gen/`) and clang's objects to link with.
- The TUs are the 2099 compile commands of `ninja -t commands d8` (2079
  C++, 20 C).  Each is compiled by `vpp -x c++ -c` with the build's own
  command line, minus `-MD -MF` and `-mllvm X`, in the out directory.
- One run with `-j 8` takes about 4 minutes; `roots.py` about 12.

## Results

| | TUs |
|---|---:|
| compile | 224 (20 C, 204 C++) |
| refused or rejected | 1874 |
| crash | 1 (fixed in this PR, below) |
| timeout | 0 |

Of the 224 objects only 45 contain code: zlib (21), libc++abi (9), some of
abseil and partition_alloc.  The other 179 are torque-generated TUs that are
empty in this configuration.  No TU of `src/` with code compiles yet.

Linked into d8 with clang's other objects (clang's link line, with
clang's `private_typeinfo.o`: see bug 3), vcc's 222 objects give the same output on a
smoke script (recursion, arrays, Map, classes, JSON, regexps, BigInt, Date,
floating-point printing) and the same status as clang's d8 on 968 mjsunit
tests (every tenth; 791 pass with both, 0 differ).  So far no miscompile, but
the coverage is small: the code that is vcc's is zlib, a few abseil
functions, and libc++abi.  The one link failure is a vcc bug (below).

## The first error is not the cause

A TU's first error is usually not the problem to fix.  When the parser
cannot read a declaration it keeps it as tokens; `analysis_complete`
reports that only if analysis found no other error (`lower/compile.cpp`), and
analysis nearly always finds one, because every later use of the lost
declaration fails.  So the error printed is a consequence, and the cause is
never printed:

```c++
template <class... T> struct S { using F = T...[0]; };   // kept as tokens
auto f();
int x = f();    // vcc prints only this error
```

(`bench/v8/repro/hidden-refusal.cc`.)

In V8 this hides the main blocker.  `<tuple>` in V8's libc++ uses pack
indexing (`_Up...[0]`, tuple:609), and the tuple class template is lost in
1541 TUs, but only 225 TUs report it.  The rest report something that
follows from it, such as `bit-field.h:43` ("undeduced placeholder", 1167 TUs).

`bench/v8/roots.py` therefore asks the front end directly: `-fsyntax-only
-fcxx-dump=unsupported,analysis` lists every declaration kept as tokens and
every construct without rules, and a construct marked `held=` (blocked by
another declaration's failure) is dropped as a consequence.  The tables
below rank these roots by the number of TUs that contain each one.  Most of
them sit in headers every TU includes (libc++, abseil, `src/base`,
`src/common/globals.h`), so a TU compiles only once all of its roots are
fixed: the counts show how widespread a root is, not how many TUs compile
after that one fix.

**Fix 0 (diagnostics, small):** report the first declaration kept as tokens
(the `analysis_complete` failure) even when other errors follow, ahead of
them or as a note.  It changes the stderr of erroneous inputs, so
`vcc-diag.py` and `cxx-sema.py` snapshots need a bless.

## Roots ranked by TUs

Reproducers are in `bench/v8/repro/`; each is a few lines that clang
accepts with `-std=c++20` (vcc: add `-nostdinc++ -isystem
/usr/lib/llvm-23/include/c++/v1` for the two that include `<compare>` and `<typeinfo>`).  Estimates: S = under a day, M = a few days, L = a week or more.

### 1. V8's libc++ (trunk, newer than Debian's libc++ 23)

V8 pins libc++ at `def01bd0`.  Of its 108 public headers, 56 compile alone
with V8's flags and 52 do not:

| root | TUs | headers alone | reproducer | where in vcc | est. |
|---|---:|---:|---|---|---|
| pack indexing `T...[0]`, C++26 (clang accepts it in C++20 with a warning): `tuple:609`, also `integer_sequence.h:92`, `concat_view.h` | 1541 | 41 | `pack-indexing.cc` | parser: pack-index-specifier/expression; [temp.variadic] P2662 | M |
| `friend auto operator<=>(N, N) = default` on a class with no data members: `__optional/nullopt_t.h:35` | 1760 | 1 | `nullopt-spaceship.cc` | [class.compare.default] `class/defaulted-comparison.cpp:413` | S |
| `__attribute__((enable_if(true, "")))` on a function template (`_LIBCPP_PREFERRED_OVERLOAD`): `math.h:412` | 1391 | 5 | `math-enable-if.cc` | [temp.fct] `template/function-template.cpp:107` | S |
| requires-clause on a defaulted special member: `atomic() requires ... = default`, `__atomic/atomic.h:262` | 1245 | 4 | `atomic-requires-default.cc` | [temp.constr] `class/class-specifier.cpp:1871` | M |
| leading GNU attributes with an effect (`[[gnu::returns_nonnull, gnu::malloc]]`), `barrier:99`; also abseil's `raw_logging.h:131` | 1233 | 1 | `barrier-gnu-attrs.cc` | [dcl.attr] `declaration/simple-declaration.cpp:927` | S |

After these, about ten roots of 1400-1800 TUs are lookups in libc++ that
fail because of a declaration lost above: ADL in `swappable.h:50`
([basic.lookup.argdep], postfix-expression.cpp:2409), `num_get`'s base
(`num.h:345`), `monostate` (`variant`), `string:1181`/`2504`/`2544`.  A
standalone reproducer of the variable template partial specialization at
`string:2544` (`variable-template-partial-spec.cc`) compiles, which supports
reading these as consequences.  Rerun `roots.py` once the five above are
fixed.

### 2. Parser: grammar abseil and V8 use

| root | TUs | reproducer | est. |
|---|---:|---|---|
| `A<T> a(M<T>(s.data));`: a declaration statement that is an object with a parenthesized initializer, parsed as a function declarator (`inlined_vector.h:746`). [dcl.ambig.res]: when the declarator does not parse, it is an expression | 1080 | `ambiguous-declaration.cc` | M |
| `requires(all_v<is_s<Args>...>)` after a function declarator: the pack expansion inside the parentheses is read as a fold-expression and fails (`src/base/once.h:96`) | 1168 | `requires-paren-pack.cc` | S |
| a parameter of pointer-to-member type through a dependent name, `bool (id<T>::type::*m)()` (`absl/synchronization/mutex.h:840`, 1245, 1255: class `Condition`) | 1135 | `dependent-member-pointer-param.cc` | S |
| `using Compare::Compare;` inheriting from a template parameter: afterwards `Compare` no longer names the type, so `base(Compare c)` and `operator Compare()` fail (`absl/container/internal/btree.h:178`, 234) | 964 | `inherit-ctor-from-param.cc` | S-M |
| an attribute on a using-declarator, `using n::f [[clang::annotate("...")]];` (`absl/memory/memory.h:99`, ABSL_REFACTOR_INLINE) | 1089 | `using-declaration-attribute.cc` | S |

### 3. Analysis: attributes and declarations

| root | TUs | reproducer | where | est. |
|---|---:|---|---|---|
| an attribute after the parameters, `operator->() [[clang::lifetimebound]]` (`src/base/strong-alias.h:85`, V8_LIFETIME_BOUND) | 1180 | `lifetimebound-after-params.cc` | [dcl.fct] `declaration/parameter-declaration-clause.cpp:518` | S |
| `[[clang::nomerge]]` and other leading attributes with an effect (`absl/base/macros.h:63`) | 1362 | `leading-nomerge.cc` | [dcl.attr] / [dcl.fct.def.general] `class/constructor.cpp:3912` | S |
| `[[clang::annotate(...)]]` inside a GNU attribute list (`absl/utility/utility.h:81`) | 1098 | (as above) | [ext.gnu] `ext/gnu/attribute.cpp:641` | S |
| a class template declaration of a name declared as something else (`src/objects/instance-type.h:19`, `template <typename T> class Tagged;`) and a class template head whose name is not an identifier (`tagged-impl.h:33`) | 1290 / 1127 | not reduced | [temp.class] `template/class-template.cpp:352`, `:94` | ? |
| operator on an incomplete class operand (`src/common/globals.h:897`) and `globals.h` enums with constant-evaluator gaps (`evaluator met L3748 (binary)`, `globals.h:2685`) | 1199 / 1138 | not reduced | [over.match.oper] `operator-candidates.cpp:515`; [expr.const] `constant-evaluation.cpp:802` | M |

Many of the roots ranked here have a cause higher up (most of these TUs
contain all of them), so the order to work in is: Fix 0, then table 1, then
table 2, then rerun `roots.py`.

### Small groups (TUs whose only failure is one root)

- boringssl (320 TUs, 1 compiles): `crypto/internal.h:1756`/`1761`, a
  `static_cast` the analysis rejects (61 TUs, [expr.static.cast]), then
  `[dcl.enum] enum-specifier.cpp:523` (32 TUs).
- `[basic.lookup.qual] name-lookup.cpp:1072` (227 TUs, the only root they
  have): a qualified name declared by a declaration with no rules.
- partition_alloc: `safe_conversions_impl.h:394` static_assert (40 TUs) and a
  private member access (40 TUs).
- libc++'s own sources (`third_party/libc++/src/src`): duplicate variable
  definitions in `chrono.cpp:152` and `filesystem_clock.cpp:49`
  ([basic.def.odr]), `atomic.cpp:112`.

## Bugs found

1. **Fixed on main (5015cae91, in parallel with this audit): `--target=x86_64-unknown-linux-gnu`
   dropped the system include directories** on an x86-64 Linux host: any
   `--target` cleared `job->hosted`.  V8's GN build passes it on every TU.
2. **Fixed: heap-use-after-free in `nested_name_specifier`**
   (`basic/name-lookup.cpp`): a reference into `type_table` was kept across
   `require_complete`, which can grow the table.  It segfaulted on
   `highway/src/hwy/abort.cc` in about one run in three (it depends on
   ASLR); ASan pointed at it.  After the fix, 148 sampled V8 TUs run clean
   under ASan.
3. **Open: the fundamental type_infos are not emitted.**  The Itanium ABI
   has the TU that defines `__cxxabiv1::__fundamental_type_info`'s key
   function (libc++abi's `private_typeinfo.cpp`) emit `_ZTI` for every
   fundamental type, a pointer to it and a pointer to const (clang:
   `EmitFundamentalRTTIDescriptors`).  vcc emits 2 typeinfos where clang
   emits 77, so d8 does not link with vcc's libc++abi (`typeinfo for void`,
   `std::nullptr_t` undefined).  Reproducer: `fundamental-typeinfo.cc`.
   `lower/typeinfo.cpp`, S.
4. **Open: a declaration kept as tokens is not reported when other errors
   follow** (Fix 0 above).  This is why the per-TU first error points at
   consequences.

## Next steps

1. Fix 0, then the five libc++ roots of table 1.  `for h in <libc++
   headers>: #include <h>` with V8's flags is the fastest test (52 of 108
   fail today) and needs no V8 build: a harness in the style of
   `cxx-include-guard.py` would keep it green.
2. Table 2's parser fixes; together with table 1 they cover the headers
   every V8 TU includes (abseil containers, `src/base`).
3. Bug 3 (fundamental type_infos), so that d8 links with all of vcc's
   libc++abi.
4. Rerun `bench/v8/roots.py`; once `src/base` compiles, `bench/v8/link.py
   --mjsunit 10` starts testing V8's own code.
