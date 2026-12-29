# vcc: TODO before a production toolchain

Open defects and missing features, each with how it is validated.  Closed items are
removed (git history has them).  An item is done when its test exists, fails before
the fix and passes after.  Larger work has a plan in `doc/`; which modules exist and
what they do is in `doc/STATUS.md`.

Notation: **[P]** confirmed by a program that shows it, **[R]** from reading the code only.

File names and line numbers in older items predate the restructures and the
move from `.c` to `.cpp`; search for the function the item names.  Items that
name the direct emitter or a fallback to it predate its removal (2026-12-03)
and need rechecking against VIR.

## Left by vcc's build with vcc2 (2026-12-29)

- [ ] **[P] `if (a.empty()) return a; return a.substr(1);` keeps `substr`'s check** (`string_view`, `-O2`): the object refers to
  `std::__throw_out_of_range_fmt`, clang's does not.  A program of C++ that is linked as C then needs `-lstdc++`: vcc's own
  build with `CMAKE_C_COMPILER=vcc2` (`v++` always links as C++).  Validated by a shape test without the call.
- [ ] **`-ffile-prefix-map` and `-fdebug-prefix-map`**: `v++` ignores both in silence; `v++2` has the macro half and warns
  that debug information keeps the paths.  Validated by the `.file` lines of `-g -S`.

## Without GCC and clang

- [ ] **T-own-toolchain [P] What a program needs of GCC or clang on x86-64 Linux** (doc/PLAN-own-toolchain.md).
  `vtest own-toolchain` lists it by name, from the `xfail kind=NAME` lines in `src/test/own-toolchain`.
  *Validate:* the suite without such a line.

## Left by Qt (2026-12-27)

Qt Base 6.12.1, static, compiles with vcc (1215 files at `-O0`, `-O2` and
`-O3`), and 441 of its test programs of one file give what clang's give.
With libstdc++ 13 that needs the fix of `<new>`'s redeclared `launder` too, on
branch claude/nice-ritchie-yk41xy and not on main when this was measured.
Validated by a run or diagnostic test each:
- `using Base::Template;` in a class template whose dependent base alone
  derives from `Base`: `Template<int>` is refused ("is not a template").
- `template <class T, T... c> operator""_x` (GNU's string literal operator
  template) is refused: "a choice among literal operator templates".
- `N::operator""_a(1)`, a literal operator called by its qualified name, is
  refused as not analysed yet.
- A variable template's specialization is initialized where it is first used,
  not at the end of the translation unit, so its initializer cannot name a
  class completed after that ([temp.point]/7).
- A generic lambda's conversion function whose `noexcept` names the parameter
  is mangled `fL0p_`, clang's is `fp_`.
- `alias("f")` of a constructor or destructor, or with internal linkage, is
  refused as not analysed yet.
- An error in a member's initializer is reported without "in instantiation of
  default member initializer ... requested here".
- Template-heavy C++ takes five times clang's code: HarfBuzz's
  `hb-subset-table-layout.cc` at `-O2` has 3.7 MB of `.text`, clang's 0.74 MB
  (vcc's `-O0`: 1.6 MB), and keeps 330 kB of `__PRETTY_FUNCTION__` strings.
  `-fno-inline` tells how much of it is inlining.
- `-fno-inline` keeps no constant across a call that stays: clang finds a
  static function's constant result or argument there too.

## Left by Daniel Lemire's 13 libraries (2026-12-27)

The ports are `packages/ports/*-tests` (`packages/library-tests.cmake`).

- [ ] **C++ has no -Wuninitialized**: C's is `frontend/c/uninitialized.cpp`, over C's tree; sema2 has no flow
  analysis to put it on.  simdjson's `iterate_char_star_should_not_compile` is a program that only this warning
  (`-Wall -Werror`) refuses, so its port fails with 179 of 180 tests passing.
  *Validate:* `cxx/diag` cases against clang; `packages.simdjson` passes.
- [ ] **AVX-512 masks**: what is still a stencil is in PLAN-x86-vir.md: masked arithmetic, the 128- and 256-bit forms, the `k` operations in C.
  *Validate:* `vtest x86-intrinsics`; the libraries' speed against GCC's.
- [ ] **-Wshift-count-overflow in the untaken arm of a constant `?:`**: `64 == 64 ? ~0ull : (1ull << 64) - 1` warns in
  C++; clang does not evaluate that arm and says nothing.
  *Validate:* a `cxx/diag` case.

- [ ] **fast_float's from_chars takes 1.4 times GCC's time** (311 instructions a number, GCC 191): no hot spot; values
  spilled round the eight-digit steps, the parsed-number struct passed through memory, `from_chars` left a call.
  *Validate:* the port `fast-float`'s benchmark, instructions a float.

- [ ] **T-silent-link  `v++` says nothing when `vlink` is not beside it**: the link's exit status 127 becomes exit status
  1 without a message.  *Validate:* a driver test with a `v++` alone in a directory: an error that names `vlink`.
- [ ] **Run time left against GCC in these libraries**: simdjson's on-demand parsing 1.9 to 2.1 times, its DOM parsing 1.4
  to 1.6, ada's `url` 1.5, CRoaring 1.23 (geometric mean; `cardinality64` and `and_cardinality` over 2), EWAHBoolArray
  1.24, FastPFOR 1.3 over its whole program.  Not profiled yet.
  *Validate:* the libraries' own benchmarks, GCC and v++ side by side.

## Left by Blink's unit tests (2026-12-27)

From the review of that change (#1734); clang 23 accepts or prints what is said here.

- [ ] **C++: a lambda's default argument that names a local type of the function template around it.**  Valid code is refused:
  `template <class T> int f() { struct L { int q = 6; }; auto g = [](L l = L()) { return l.q; }; return g(); }` says "no
  matching function for call", and `enum L { a = 3 }; auto g = [](int l = a) { return l; };` "redefinition of enumerator 'a'".
  The argument is instantiated at the call, without the block's declarations, and makes the type again; clang instantiates it
  with the lambda-expression, so an ill-formed one that nothing uses is an error there and none here.  Also of a generic
  lambda and of one in another.
- [ ] **C++: a constructor a default member initializer calls is instantiated though nothing uses the default.**  With
  `template <class T> struct Q { int v; Q() : v(sizeof(T)) {} Q(int) : v(sizeof(T)) {} };` and an incomplete `Never`, an unused
  `Q<Never> a = 1;` is refused, and so is `R r = R();` with such a member in `R`.
- [ ] **C++: `const N u = (N)&u; int a[u ? 1 : 2];` is refused** (`N` an integer as wide as a pointer).
- [ ] **C++: `__PRETTY_FUNCTION__` and `source_location` names**: around a lambda `typename Tr<T>::t` and `decltype(T())` are
  written `int *` and `int`, clang's `typename Tr<int>::t` and `decltype(int())`; `template <> void f(int)` is `f(T)`; an
  unnamed struct's constructor; the location of the copy a `[=]` makes.
- [ ] **`-fmerge-all-constants` merges less than clang does**, which no valid program can tell: not a volatile const, a const
  union, an array of vectors, a class object a reference binds to made from a list (`const P &r = {1, 2};`), a constexpr
  variable with a constexpr destructor, nor a list of a class whose constexpr constructor makes the elements.  C ignores the
  option.
- [ ] **C++: `template <class T> int f(int = no<T>()); sizeof(f<int>())` is accepted** with an ill-formed body of `no<int>`; clang
  instantiates it, as both do where `f` is no template (`diag/sema2-default-used-unevaluated`).
- [ ] **C++: `constexpr int f(int); template <class U> class C { friend int f(U); }; C<int> a;` is accepted**; clang refuses the
  friend without `constexpr` once it is instantiated.

## Left by Chromium's unit tests (2026-12-26)

From building and running them, and from the review of that change; each was tried against clang 23.

- [ ] **C: `-fsanitize=array-bounds` checks nothing**, with a warning; in C++ only with `-fsanitize-trap` (no run-time library).
  Validate: `cxx/run/sanitize-array-bounds`'s forms as C.
- [ ] **C++: `-fsanitize=array-bounds` traps on `a[n]++`, `v[n].x = 1` and `(m[n])[0]`, which clang lets through**: all three
  do access the element past the end.  Clang checks the index only as an address's there.
- [ ] **C++: `sizeof` of an array of 2^59 bytes or more, and `&a[i]` in a constant expression for an array over 4 GiB.**
- [ ] **C++: `int * [[gnu::weak]] p` is refused**, where clang warns that the attribute is ignored.
- [ ] **vasm: `b = a`, references to `b`, then `b = c`** is a redefinition, where MC assigns again.
- [ ] **sema2: memcpy between `void *` in a constant expression** keeps the types converted to `void *` by address, not by
  pointer: with `constexpr const void *gp = &g.k;` and another conversion of the same address in the evaluation a copy is
  refused, or one too long accepted.  A class with a const member is refused ("modification of object of const-qualified type");
  a copy from a volatile object is accepted.  Clang does neither.
- [ ] **vasm: 15 VEX instructions are not known** (`vgf2p8mulb`, `vgf2p8affineqb` and `vgf2p8affineinvqb`, EVEX too: libgcrypt leaves its GFNI code out, `vfmadd213sd`, ...), with or without `{vex}`; **`{evex} kmovw`**
  is given the VEX encoding without a message.
- [ ] **C++ mangling: a designated initializer in a signature** (`decltype(init<T>(t, Y{.x = 1}))`) is written as
  `tl1YLi1EE`, clang's `tl1Ydi1xLi1EEE`: the Aggregate keeps its values, not the designators.
  *Validate:* `src/test/cxx/mangle/cast-to-class-in-signature.cpp`.
- [ ] **C++ mangling: a prvalue of the class itself in a list, in a signature**: `D{D(d)}` is written `tl1Dfp0_E`,
  clang's `tl1DcvS1_fp0_EE`, and `Y{{D()}}` `tl1Ycv1D_EE`, clang's `tl1Yilcv1D_EEE`: no node is made for the list.
  *Validate:* `src/test/cxx/mangle/cast-to-class-in-signature.cpp`.
- [ ] **C++ mangling: `decltype((&g)(1), t)` with an overloaded `g`** is written `L_Z1giE`, clang's `adL_Z1giE`.
- [ ] **C++ mangling: `A::template v<T>` in the signature of a member template, `A` its class's parameter**, is
  `sr1n2RPIlEE2v...` with the class `A` is, clang's `srS2_2v...` (the substitution of the parameter's argument).
  *Validate:* `src/test/cxx/mangle`.
- [ ] **C++: `[=] { return s.m; }` of a constexpr class object in a template captures `s`** (4 bytes, clang 1).
- [ ] **`&&label` in a function without a computed goto is the address of a trap after the function**: base's
  `StackTraceTest.TraceStackFramePointers` compares it with a return address.  VIR has no marker for the place.

## Review of 2026-12-24

From reading main at `20d057578a` module by module; checked again in part at `94116f7718`.  R24-63 to R24-91
come from the documents deleted that day; those marked [P] were tried at that commit.  "Reviewer" marks what a
reviewing agent reproduced and nobody repeated.

The headings say what an item counts as for the release (proposed 2026-12-24, not decided: doc/PLAN-release.md, G1),
by its effect, whoever found it and however sure it is.

**Counts as tier 1: wrong output, or a valid program or command that fails**

- [ ] **R24-2 [P] x86-64: 40 `int` arguments, then a `double`, is refused at `-O0`** ("too many call
  arguments"): `x64_vir_call_rest_on_stack` in `arch/x64/vir/function.cpp`.
- [ ] **R24-3 [P, reviewer] A loop header with over 64 parameters, one of them narrowable, is "cannot
  compile function"** from `-O1`: `vir/pass/narrow-parameters.cpp`.
- [ ] **R24-8 [R] Returns-twice functions are listed in four places** (`prepass.cpp` twice,
  `lowering-driver.cpp`, `opt/tail.cpp`); none has `vfork` or `getcontext`.
- [ ] **R24-18 [P] `v++ x.cpp -o /dev/null` fails** ("cannot create a temporary object next to /dev/null").
- [ ] **R24-26 [P, reviewer] `--fix` writes the lexer's copy of a file**: a byte order mark becomes spaces and, with
  `-std=c11`, every trigraph is rewritten.  By reading, it overwrites a file changed since it was read.
- [ ] **R24-27 [P] `v++ -MD a.c -o prog` writes `prog.vcc-0.d`** naming the temporary object, not `prog.d`.
- [ ] **R24-28 [P, reviewer] `--sysroot` changes the libraries of a link on Linux but not the headers**; aarch64 Linux
  from x86-64 has no system include directories; `@file` works only on a link; `-fPIC -fno-pie` stays PIC.
- [ ] **R24-30 [R] `link-mingw.cpp`: many commas in `-Wl,` write past the argument array.**
- [ ] **R24-31 [R] Limits passed without a message**: 65,536 line markers, 4,096 `push_macro`, `-MT` of 4,096 bytes,
  messages of 2,048 bytes.
- [ ] **R24-33 [P] C++: `#pragma clang attribute push` drops everything but `target`** without a message.  `#pragma weak a = b`
  is refused, as the `alias` attribute is.
- [ ] **R24-107 [R] x86-64: the address spaces 256 to 258 (`__seg_gs`, `__seg_fs`, `%ss`) and 270 to 272 are refused** in C, and
  the attribute in C++.  They were dropped in C, so an access went without its segment.  A Linux x86-64 kernel needs them.
  The spaces 0 to 14 are all plain memory; a higher number is refused, as are a value-dependent one
  (`template <int N> using in = int __attribute__((address_space(N)))`) and an object of a class with constructors in one.
  *Validate:* `diag/sema2-address-space-not-yet.cpp`.
- [ ] **C: `#pragma pack`'s malformed operands are ignored without clang's warning** (`-Wignored-pragmas`, `-Wpragma-pack`);
  the layouts are clang's, but for `(push, int, 1)`, `(push, a.b, 1)` and `('1')` in C23, which it ignores, and `(1wb)`,
  which it applies.
- [ ] **C: a `#pragma pack` inside a struct's body changes the outer struct**: 18 bytes, clang 32.
- [ ] **C: `#pragma options align=packed` and `#pragma align` do nothing**, without a message (C++ refuses the class).
- [ ] **`#pragma redefine_extname`, what is left**: a function of `namespace { extern "C" int foo(void); }`;
  `int foo(void); int foo(void) __asm__("lab");` after the pragma.
- [ ] **C++: `#pragma weak` and `#pragma redefine_extname` after a use of the name** change the symbol of the use too; clang's
  reference keeps the name it was emitted with (`extern "C" int foo(void); int g(){return foo();}`, the pragma, a second
  use: `U foo`), and what is weak and defined later is weak.  It needs the symbols that are emitted (known in lowering),
  not the expressions analysed.  *Validate:* a `cxx/run` symbols test: no use are `sizeof`, `decltype`, `noexcept`,
  `typeof`, an inline member, a local class, a lambda's body, `constexpr auto p = &foo;`, `static void *p = (void *)foo;`,
  `if constexpr (false)`, `if (0)`, `0 ? foo() : 1`, what follows a return, `g<&foo>()`; uses are `template <> int g(int)`,
  `int M::z = foo();`, an explicit instantiation, a default argument, a static that is used or has a constructor.
- [ ] **C: the same pragmas take as a use** one in a static or inline function that nothing has emitted yet, in `sizeof`,
  `typeof` and `if (0)`; clang does not.
- [ ] **R24-103 [P] C++: names still exported under `#pragma GCC visibility push(hidden)`** that clang hides:
  a class first named by a friend declaration inside the region (`struct H { friend struct FS; };`, `FS` defined after it);
  a specialization outside it whose argument is hidden, `&hidden_var` or a class template (`tv<&hidden_var>()`,
  `tt<HT>()`).  Also: a function first declared by a friend declaration, and a class first named in a parameter
  (`void par(struct PS *);`).  Also: a specialization with a hidden type in a function type (`f<void(H)>()`) or a
  pack (`g<int, H>()`).  *Validate:* `cxx/run` symbols, `pragma-visibility-weak-extname.cpp`.
- [ ] **R24-104 [P] `-O1 -g`: a value the debugger could have is optimized out**: in `long v = *(unsigned char *)p; int w = v;`
  `v` is shown as `<optimized out>` and `w` is right.  The load now has `w`'s type, and a register would hold `v` too, but
  a 4-byte spill slot would not.  *Validate:* `debug-info`.
- [ ] **R24-35 C++ headers of libstdc++ 15 that fail**: `<iostream>` and 8 others at `-std=c++98`, `<ranges>` and 5
  others at `-std=c++26` (also at C++23).
- [ ] **R24-44 [P] vlink x86-64: wrong programs with exit status 0.**  A reference
  into a discarded COMDAT group becomes address 0 (arm64 has the check); TPOFF32, DTPOFF32 and 8- and 16-bit relocations
  have no overflow check, and GOTPCRELX is relaxed when the target is over 2 GB away (`arch/x64/ld/relocation.cpp`); a
  mergeable section with relocations loses them (`ld/input-sections.cpp`).
- [ ] **R24-46 [P] Objects with very many sections**: from 65,280 sections the ELF writer's count wraps and the object is
  wrong, exit status 0 (`platform/linux/elf.cpp`); the PE linker refuses our own objects above 32,767.  Group headers (ELF)
  and COMDAT lookup (PE) are quadratic: 40,000 groups take 1.78 s, clang 0.14 s.
- [ ] **R24-48 vbuild: a command that fails after writing its output counts as done in the next build**
  (`bin/vbuild/build.cpp`); ninja runs it again.  vbuild has no registered test.
- [ ] **R24-51 port/**: `fault.cpp` replaces `reserve.cpp`'s SIGSEGV handler without calling it (`vtest --record`), so a crash can
  be reported where there is none; `task.cpp` waits forever if no thread can be created; found by reading.
- [ ] **R24-53 [P] The requires-clause in symbols.**  A constrained member of a member class
  (`A<int>::B::f() requires ...`) has none in its symbol, so it does not link with clang's objects.  Branch
  `cxx/mangle-member-class-constraint` writes it, but then refuses programs that compile today: the mangler does not find
  `A`'s own members (`requires ok`), and has no rule for an alias of an alias, `A::v`, enumerators, `sizeof(B)`,
  `typename A::O`, `requires (B b) {...}` or `!requires {...}`; `static constexpr int w` of `B` gets the wrong prefix.  Direct
  members have most of these gaps today, and `requires (fn())`, `sizeof(Tm<T>)`, `sizeof(m)` and constrained friends
  defined in the class.  Lands when no program that compiled is refused (reviewer; `requires ok` reproduced).
- [ ] **R24-54 [P] Explicit instantiation instantiates an unsatisfied member defined outside its class**
  (`template <class T> void A<T>::h() requires (sizeof(T) > 9) { T::q(); }  template struct A<int>;`), whose body may be
  invalid for `T`: refused, clang accepts ([temp.explicit]/10).
- [ ] **R24-62 vlink: a linker script whose addresses never settle hangs the link** (`ld/link-run.cpp`), and an archive not
  named `.a` is loaded whole.
- [ ] **R24-101 [R] C++ ignores `#pragma STDC FENV_ACCESS ON`**, in both analyses and without a message: `1.0 / 3.0` under it
  is folded in the default rounding mode.  C honours it (`cc::AstBodyFlagFenvAccess`); C++ functions carry no such flag
  (`codegen_body_flags`).
- [ ] **R24-102 [R] sema2: a chain of 20,000 `__int128` operators is refused** ("nested deeper than the stack allows").  Each operation makes a temporary object (`Lowering::continues_chain`).
- [ ] **R24-184 [P] sema2: a chain of about 700 to 1,000 function templates with a deduced return type is refused** ("nested deeper
  than the stack allows"), each calling the one before with arguments that do not depend.  Their bodies are analysed when the first is
  instantiated, one inside the other; `-fcheck-uninstantiated-templates` analyses each at its definition and takes 3,000.
  *Validate:* such a chain of 3,000 compiles without the option.
- [ ] **R24-185 [P] sema2: a lambda-expression in a default template argument is of another type at each use of the template-id in
  a template.**  With `template <class T, class F = decltype([](T) {})> struct W;`, a member typedef `using X = W<T>;` is another
  type inside a member function than in the class, and `typename H<T>::template I<>`, `I` a member template with such a default
  argument, written twice is two types.  clang has one type in both.
  *Validate:* a cxx-run test of the two shapes agrees with clang++.
- [ ] **R24-186 [P] sema2: no `-Wdeprecated-declarations` for a member named through a template**: with a class template `D` whose
  data member, member function, member class and typedef are `[[deprecated]]`, their uses in `template <class T> int g()` through
  `D<T>` give four warnings in clang when `g<int>` is instantiated, none here.
  *Validate:* a test under `src/test/diag` with clang's four lines.
- [ ] **R24-108 [R] C++: a template sees private members that only its user may name**.  With
  `template <class T, class = void> struct Sees { static constexpr int v = 0; };`, a partial specialization for
  `decltype(void(T::hidden))` with `v = 1`, and `C::hidden` private, `Sees<C>::v` is 1 inside a member or friend of `C` (0 with
  clang and GCC), and 1 from then on everywhere.  The arguments of a partial specialization are substituted with the access of
  the place that asked.  *Validate:* a `cxx/run` program whose value tells.
- [ ] **R24-110 [R] Symbols that differ from clang's**, so that they do not link with its objects.
  `requires Sm<decltype(a)>` of a generic lambda is `SmIS1_E` for `SmIDtfp_EE`.  Reported by a reviewer,
  not reproduced: a member function of a local class in a non-template `auto` function has a tag that clang leaves out.
- [ ] **R24-126 [R] sema2: more symbols that differ from clang's**, all in signatures.  A constant argument of a concept-id keeps
  its conversion: `Sz<T, (int)sizeof(char)>` is `XcvLm1EE` with `i` for clang's `Li1E`, `Cp<T, fn>` has an `X..E` around the function,
  `Sz<T, S(2).m>` is `Li2E` for `Xdtcv1SLi2E1mE`.  In a member class of a class template, clang's `gssr1OIiE` for `O<U>::s(t)` and
  for a typedef-name of the class, `sr1OIiE1IIlEE` for `I::s2(t)` in `O<U>::I<V>`, `sr1KE` for `O::K::s3(t)`; in
  `this->G::k(u)` it leaves `sr1G` out.  `p[1]->k(u)` and `p[1].k(u)` of a pointer that is
  not dependent have `dtdepl` for `ptix` and `dtix`.  Three lambdas, each in the default argument of the next one's parameter, are
  numbered in another order.  A generic lambda in a member template's default template-argument may be numbered one too high.  An
  init-capture named in the trailing return type of a default argument's lambda has an `Ed_` clang leaves out.  A lambda of an alias
  with known arguments is `S::$_0`, so the unit's own, in a data member of a class template (clang's `SUliE_`), and one for all of the
  class's specializations in a member function (clang makes one each); one in a member template's default type writes `UliE_` for
  clang's `UlT_E_`.  Also of lambdas: `DTplfp_` for `DTplfL0p_` in a function with a parameter in its trailing return type, `TM3$_0` in
  a member template's signature, one in a default template argument, the numbering after a requires-clause, `A3$_2` for
  `AUlTL0__E_` in a class template's member's requires-clause; and a member's
  requires-clause that names its own parameter, `int o(C c) requires requires { c + 1; }`.  *Validate:*
  `cxx/mangle/own-class-in-signature.cpp`.
- [ ] **R24-127 [R] sema2: valid code that is refused, found in review**: a fold-expression over a pack known in part
  (`requires(X... x) { (x + ...); }` named with `int, X...`); `requires T::q || sizeof(F) > 1` with an invalid left operand, rebuilt in
  a template; `requires(T t) { t.z; }` where `z` is a type, which is false; a captured pack that is expanded in part; `xp(P<int>(), 1)`
  for `template<class... T> void xp(P<X<T>...>, T...)` with `template<class T> using X = int`; a generic lambda with a template
  template-parameter in an alias template that is named in a template; in an alias's requires-expression, a lambda's constraint that
  names the requires-parameter; `constexpr int k = sizeof(U)` of a body as an alias's argument; `[c](this auto self, int n)`.  *Validate:*
  `cxx/run/sema2-requires-with-pack-known-in-part.cpp`.
- [ ] **R24-176 [R] sema2: a function of an inline namespace defined through the enclosing one is refused where that one declares
  the name too** ([namespace.def]/7: `S &lib::put(S &, const char *) {...}`, `put` declared by `lib::v1` and, with other parameters, by `lib`);
  a friend declaration and a function template likewise.  The declaration that matches the type decides, so the choice of the
  region has to wait for the declarator (`declarator_qualifier`, `decided_in_inline_set`).  *Validate:* `diag/sema2-definition-in-inline-namespace.cpp`
  compiles and moves to `cxx/run/qualified-definition-in-inline-set.cpp`.
- [ ] **R24-131 [R] sema2: private access leaks through variable templates and partial specializations**, as it did through
  concepts: `template<class T> constexpr bool v2 = requires(T t) { t.x; };` first asked in a member of R, whose `x` is private, is
  true, and is then so everywhere; the constraint of a partial specialization likewise.  *Validate:*
  `cxx/run/sema2-concept-has-its-own-access.cpp`.
- [ ] **R24-132 [R] C++ parser: `BJ<map>::object_t::value_type{1}`**, a braced conversion to a member type of a class the parser
  does not know (it comes of an argument of a template template-parameter), is a syntax error, in both analyses; `value_type(1)`
  is taken since 2026-12-25.  Of the same class, a static member function named in parentheses, `(BJ<map>::object_t::vt)(6)`, may
  be a cast to the parser: "statements the parser kept as tokens".  *Validate:* the braced forms in `cxx/run/sema2-qualified-type-conversion.cpp`.
- [ ] **R24-128 [R] C++, both analyses: temporaries destroyed too early**, read after their destructor ran: `const D &h =
  E(7).ar[1];`, `static R s = c ? R{D(3)} : R{D(4)};` and `E().*pd` bound to a reference ([class.temporary]/6).  *Validate:* a
  `cxx/run` program that counts destructors.
- [ ] **R24-130 [R] sema2 for the Windows target: a static local that a template argument or a local class names is two symbols**, so
  its `.refptr.` stub is written twice and the assembler refuses the unit; it is defined here and needs no stub.  *Validate:*
  `cxx/run/static-local-of-uncalled-function-template.cpp`, `vtest --msvc-root`.
- [ ] **R24-129 [R] sema2: `<chrono>` costs 3.71 G instructions; the first analysis took 2.03** (`vpp -fsyntax-only`,
  libstdc++; peak memory is 14-35 % lower on every header).  *Validate:* `perf stat -e instructions:u`.
- [ ] **R24-136 [R] sema2: initializations that do not run.**  A static data member of a class template that only a function
  nothing calls uses, `inline int g() { return C<int>::v; }`: its definition is required ([temp.inst]/4), and clang runs its
  initialization.  And `template <> inline int v<int> = f();`, which is no implicit instantiation, when nothing uses it.  *Validate:*
  `cxx/run/temp.inst-unneeded-static-members.cpp` as it was at `289b103f21`.
- [ ] **R24-151 [R] vlink: version scripts, from the review of #1650.**  A name in a version script that no symbol has is
  silent (lld: "symbol not defined"), with `--no-undefined-version` too, which hides a misspelled quoted C++ name.
  `.symver f@V1` and `f@@V2` with `local: *` give an empty `.dynsym` and status 0.  An `extern "C++"` pattern does not
  match a symbol the demangler gives up on: expressions, `decltype`, `requires`, floating literals, `Tt`, templates of
  conversion functions.  Plain names are compared one by one (20,000 names on 50,000 symbols: 3 s; lld's whole link
  0.03 s): a table.  With `--gc-sections` an `--as-needed` library that only dropped code uses stays in `DT_NEEDED`, and
  a dropped definition stays in `.symtab`; a dropped function's LSDA in a `SHF_LINK_ORDER` section is kept (lld's FDE rule
  asks for that flag); an undefined symbol that only `.eh_frame` refers to is reported without its place; a static
  executable with `-E` keeps every definition (lld does not).  Each with a `vlink-names` test.
- [ ] **R24-152 [R] An allocation that fails is used unchecked** in about fifty places left: `malloc`, `calloc` or
  `realloc` without `common::allocated` (`frontend/c/replay.cpp`, `frontend/pp/macro-dump.cpp`, `driver/`, `diag/`,
  `arch/*/codegen`).  The stress case `cxx-address-space-every` meets those of an ordinary compile only.
- [ ] **R24-125 [R] C++: an ABI tag of a variable is missing from the name of a closure in its initializer**:
  `[[gnu::abi_tag("t3")]] inline int iv = ret([] { return 1; });` names the closure `2ivM...`; clang has `2ivB2t3M...`.
  *Validate:* `cxx/mangle/closure-member-initializer.cpp`.
- [ ] **R24-124 [R] C++: temporaries bound to a member of an extended aggregate are destroyed too early.**  With
  `struct R { const D &r; };`, `const R &l = R{D(9)};` and
  `static const std::initializer_list<R> &m = {{D(3)}, {D(4)}};`; `static const R (&z)[2] = {{D(8)}, {D(9)}};` crashes the
  program.  Also `static R s = c ? R{D(3)} : R{D(4)};`.  *Validate:* `cxx/run/class.temporary-subobject-extends-whole`.
- [ ] **R24-142 [R] sema2: three overload and template gaps found in the review of #1638**.  A noexcept function does not match
  `template<class U, auto (*P)(U)> struct I<P>`, and the primary template is taken silently.  Valid code refused: the fold
  `(vc<T>>...)` of a pack of one, and a call with `{C(), D()}` of overloads with `initializer_list<A>` and `initializer_list<B>`
  (B derived from A, C and D from B).  Also `vm<int>=7;` as a statement is refused as "does not analyse this statement yet", where
  clang asks for a space.  *Validate:* `cxx/run` programs;
  `diag/cxx-template-argument-list-closed-by-assignment-statement.cpp`.
- [ ] **R24-82 [R] `sdiv` of the minimum by -1 is the minimum in SPEC-vir.md, but x86-64's `idiv` traps.**  No C program shows
  it, since it is undefined there; a pass that trusts the specification would.  Guard it, or make it undefined.

**Counts as tier 3: missing features and diagnostics**

- [ ] **`slp` leaves a region with more than 512 loads and stores alone** (`src/vir/pass/slp.cpp`, `ACCESSES_MAX`): it could
  take the first 512.  Validated by a `.vir` case of 600.
- [ ] **`a*b + c` is never one fma in C++**: v++ at `-O2 -march=haswell` gives `vmulsd` and `vaddsd`, clang++ `vfmadd`, so what
  fused operations gain is C's alone (C: `virbuild_float_product`, `src/codegen/vir/lower-value.cpp`).  Validated by
  `asm-shape/x64-fused.c`'s functions as C++.
- [ ] **In C a product is not fused with a sum when a conditional stands between them**: `a*b + (k ? c : d)`, and
  `a*b + (c > 0 && a > 0)`; clang fuses both, and v++ `(k ? c : d) + a*b`.  Validated by those in an asm-shape case.
- [ ] **`slp` makes no lanes of fused multiply-adds whose signs differ** (`src/vir/pass/slp.cpp`): `a*b + c` in one lane and
  `a*b - c` in the other, as in a complex product.  oourafft at `-O2 -march=znver5` takes 4.47 G cycles, 4.04 when the products
  are not contracted (clang: 4.62).  Validated by a `.vir` case and that program.
- [ ] **`slp` does not know `restrict`**: `p[0] = r[0] * s; p[1] = r[1] * s;` through restrict pointers stays scalar, since the
  second load may read what the first store wrote; clang makes lanes.  Validated by an asm-shape case.
- [ ] **n-body is 2 to 3 % slower since `slp`** (llvm-test-suite, 1.07 to 1.10 of clang's cycles at `-O2`), and nobody has measured
  why; the likely cause is the two velocities loaded at once behind two single stores.  Validated by the benchmark.
- [ ] **R24-5 [P, reviewer] `-fno-optimize-sibling-calls` is ignored by `tail-recursion.cpp`**, as are
  `disable_tail_calls` and `not_tail_called`: seen in `void` functions; a function returning a
  value kept its call.
- [ ] **R24-25 [P] `-Wformat` never warns in C on x86-64**: `format-check.cpp` returns early unless the target is
  Darwin or AArch64.
- [ ] **R24-29 [P, reviewer] JSON output is invalid when the source is not UTF-8** (SARIF shares the function);
  `#pragma diagnostic` state is lost after 4,096 changes.
- [ ] **R24-34 C++ syntax errors reported as unsupported**: `int x = a<3> 4;` gives "does not handle a declaration the
  parser kept as tokens yet" (`parser/declaration/simple-declaration.cpp`, left over from the first steps).
- [ ] **R24-37 Header units, contracts and reflection** are missing.  Named modules are done, but for a module file
  as a compile's input (`-c M.pcm`): `doc/PLAN-modules.md`.
- [ ] **R24-45 vlink options**: `-Map` and `--fatal-warnings` are accepted and do nothing (`ld/option-parse.cpp`);
  `v++ -s` is refused.
- [ ] **R24-63 The x86-64 kernel with vcc alone.**  It booted Debian on 2026-11-11, linked by another linker and with 25
  objects by clang: `.code16` and `.code32` (realmode, efi-mixed, the 32-bit vDSO, compat entry), AVX-512 in crypto,
  `.org` targets.  Open: those objects, linking with vlink, objtool without warnings, and a run on today's commit.
- [ ] **R24-69 [P, reviewer] Warnings of clang's `-Wall -Wextra` that vcc does not have in C**: `-Wstring-compare`,
  `-Wsizeof-array-argument`, `-Wsizeof-pointer-div`, `-Wempty-body`, comparisons that are always true, `1 < i < 3`.  15
  cases of `src/test/onboarding/` carry `known-gap` (the first was reproduced).
- [ ] **R24-70 [P, reviewer] Matrix types**: C++ makes the types
  and refuses their expressions, `= {}` and a dependent size (`rules/declaration/vector-type.cpp`); in C `a[1][2]` and the
  `__builtin_matrix_*` functions are missing.  Also missing in C: `__scoped_atomic_*`, `__builtin_preserve_access_index`.
- [ ] **R24-83 [P] sema2 accepts an ambiguous conversion that binds a reference**: `S` with `operator T()`, `T` with `T(S)`,
  `const T &r = s;`.  By value it is refused (reviewer).
- [ ] **R24-116 [P, reviewer] sema2's internal error (owned.h:81) for `o.::~S()`**: clang: no member named '~S' in the global
  namespace (`destructor_call`, `rules/expression/destructor-call.cpp`: a qualifier of no components).
- [ ] **R24-117 [P, reviewer] sema2 accepts `using A = int[]; auto *w = new A{1};`** with `-fsyntax-only` and fails on it when
  compiling; clang: allocation of incomplete type 'A', GCC accepts it (`rules/expression/new-expression.cpp`).
- [ ] **R24-118 [P, reviewer] sema2: `template <class... U> struct Y<int(U......)>` matches no function type**, not even
  `int(char, long, ...)` (`rules/template/argument-deduction.cpp`).
- [ ] **R24-169 [P] sema2 does not analyse `new auto(t)` of a type-dependent `t`**, nor `new auto(t...)`: a NewNode of a
  template has no place for the placeholder its instantiations deduce (`rules/expression/new-expression.cpp`).  Validate:
  `template <class... T> auto f(T... t) { return new auto(t...); }  int *p = f(1);`.
- [ ] **R24-170 [R] sema2: internal error in `storage/model.cpp:4613`** for a function template whose lambdas capture a local
  array by copy.  *Validate:* a `cxx/run` program.
- [ ] **R24-171 [R] sema2: a trailing-return-type does not see the closure's copies**: `[x]() -> decltype((x))` returns
  `int &` for `const int &` ([expr.prim.id.unqual]/2).  *Validate:* a `cxx/run` program.
- [ ] **R24-119 [P, reviewer] sema2 refuses a `static_cast` to a base's pointer to member that adds const to an array**:
  `static_cast<const int (B::*)[3]>(p)` of an `int (M::*p)[3]`; clang and GCC accept it ([expr.static.cast]/12; the
  `!as_array()` conditions of `member_pointer_cast`, `rules/expression/pointer-to-member.cpp`).
- [ ] **R24-133 [P] sema2: what the first analysis did and sema2 does not, in C++20.**
  `__PRETTY_FUNCTION__` prints the enclosing template's parameters as written, clang what they are in the instantiation
  (`generic-lambda-pretty-function`, `pretty-function-*`).  With `-mcx16` atomics of 16 bytes call `__atomic_load_16`,
  which needs libatomic; clang `__atomic_load` (`atomic-sixteen-bytes`).  Not analysed: `__builtin_bit_cast` of a pointer
  to member function (`bit-cast-member-pointer`), `sizeof(Z::x)` of an alias the parser cannot look into
  (`sizeof-member-of-opaque-alias`).  *Validate:* the named tests, `git show 289b103f21:src/test/cxx/run/NAME.cpp`, without
  their `-fno-sema2`.
- [ ] **R24-160 [R] A debugger cannot read a coroutine's variables**: they are in the coroutine's frame, which no location in
  `CodegenDebugLocal` describes; `.resume` names them without a place, and has neither the parameters nor `this`.  Validated by:
  a `debug-values` program stopped in a coroutine after a suspension.
- [ ] **R24-161 [R] C++ (sema2): a class with a virtual consteval function whose table is needed does not compile** ("a C++ function of
  the C lowering"): `struct S { consteval virtual int c() const; virtual int d() const; };`.  clang gives such a function no slot, GCC an
  empty one.  Validated by: a `cxx/run` program that calls `d` through the table; its `_ZTV` is clang's.
- [ ] **R24-153 [R] as: `.section NAME,FLAGS,TYPE,unique,N` is the section NAME, not one of its own.**  Its contents and flags are
  joined with the others' (`.section .data.rel.ro,"a",@progbits,unique,1` before a writable one makes that read-only).
  Validated by: a `vas-obj` case with two unique sections of a name, clang's object.
- [ ] **R24-154 [R] C: gaps of `_Countof`.**  `_Countof(int[n()][n()])` calls the inner `n()` once, clang twice; `__has_extension(c_countof)`
  and `__has_feature(c_countof)` are 0; `void` gives "incomplete type"; an error in `_Static_assert` has a second one behind it.
  Validated by: `vcc/countof.c` and `diag/countof_operand.c` with these.
- [ ] **R24-155 [R] as: carry-less multiplication takes operands that do not fit.**  `pclmulqdq $0,%ymm1,%ymm2`, `vpclmulqdq` of mixed widths
  or with a mask.  Validated by: `vas-obj` error cases, clang's diagnostics.
- [ ] **R24-156 [R] sema2: `(const T &)c` where two bases' conversion functions are ambiguous is refused**; clang takes the object as a T.
  Validated by: `cxx/run/expr.cast-reference-of-converting-class.cpp` with it.
- [ ] **R24-157 [R] vlink: `-static-pie` fails on `_DYNAMIC`.**  Validated by: a `vlink-dyn` mode.
- [ ] **R24-158 [R] pp: `$` in a name with a line splice in it is not split in a `.S` file** (`$FO\`, newline, `UR`).  Validated by:
  `pp-assembler-dollars` with it.
- [ ] **R24-159 [R] -g on a `.S` file with a `#define` gives wrong line numbers**: a `nop` on line 3 gets line 2; behind a `.macro`, off by
  two.  Validated by: a `vas-obj` case with `-g`, clang's object.
- [ ] **R24-144 [R] sema2: an ill-formed `==` that a defaulted comparison instantiates (review of #1644)** gives no error when
  the comparison is virtual or defaulted outside the class ([class.compare.default]).
- [ ] **R24-145 [R] sema2: templates, from the second review of #1644.**  Matching friend template-ids is cubic in overloads x
  classes (200: 17 G instructions, clang 0.9).  The symbol of an inherited constructor template with a constrained parameter has
  S3_ where clang has S2_ (`template <G<T> U> B2(U)`).  `M<int>::c(int (&)[N], Q<N>)` with `template <T N>` and a member
  template Q is refused.  A member's template constructor with an invalid body that nothing instantiates is an error.
- [ ] **R24-146 [R] `-include-pch` with a macro the header defines too (review of #1644)**: the redefinition warning points at
  `<built-in>:748:9`, clang's at `<command line>:1:9`, and its note on the previous definition is missing.
- [ ] **R24-148 [R] sema2, `-fms-compatibility` and Windows: a name only a dependent base has.**  `template <class T> struct D :
  B<T> { Item item; };` with `B<T>::Item`: clang examines the base with a warning, sema2 says the name is not declared.
- [ ] **R24-150 [P] sema2: coroutines, from the review of #1649.**  The code for destroying a coroutine grows with live
  objects times suspension points (800 objects: 4.2 MB, clang 1.4 MB).  `(co_yield a, ...)`, a fold expression over a
  yield, is refused by the parser.  `alloca` in a coroutine is refused with a message about variable length arrays.
  Each with a run test.
- [ ] **R24-177 [R] Parser: `T::m<` where `T` is a decltype's alias, and `b.m<` (review of #1682).**  The parser does not
  know the class, so it decides by the tokens, and refuses valid code in three forms: `T::m<c || c>(d)` with a data
  member `m`; `T::v<c || c> - d` and `T::v<1, 2> + d` with a variable template `v`, read as comparisons; and
  `b.m<c || c> - d` with a data member `m` where another class declares a variable template `m`.
- [ ] **R24-179 [P] sema2: temporaries of default member initializers in a constructor, where clang differs (review of #1694).**  Harmless:
  those of `A a[1]` with `a{}`, of the second element of `A a[2]` with `a{A{}}` and of `A a[2] = {};` as a default member
  initializer live until the constructor is left (clang and GCC: with the element); those of `a{c ? A{} : A{}}` and `a(1)` end before
  the body as in GCC (clang keeps them).  *Validate:* cases in `cxx/run/sema2-default-member-initializer-temporaries.cpp`.
- [ ] **R24-149 [R] sema2: from the review of #1648.**  `__builtin_clear_padding` leaves the padding of `_BitInt(9)`, `_BitInt(65)`,
  `_Complex long double` and a three-lane vector's fourth lane.  In a generic lambda, `decltype` of a structured binding of the
  template around it is refused.  An assignment through a base of a union's inactive member is no constant expression
  (`struct D { int q; }; struct Y : D { int v; }; union U { int a; Y b; }; constexpr int f() { U u{1}; u.b.q = 6;
  return u.b.q; }`: `locate_assigned` does not go through the derived-to-base conversion).  An array or pointer is taken for a `bool` template argument,
  `noexcept` or `explicit`, which clang refuses.  Each with a run test.
- [ ] **T-msvc-run-refused Programs of `src/test/cxx/run` refused for `x86_64-pc-windows-msvc`** (2026-12-27, `v++
  --target=x86_64-pc-windows-msvc -std=c++20 -w -O1` with the job's headers and each program's flags).  The Windows job takes
  every n-th program, so a new test can bring one in.  It may take these four (the others hold `assert`, which it leaves
  out): `asm-modifier-cc` (the assembler, below), `class.base.init.value-initialized-virtual`,
  `ext.pretty-function-structural-argument` and `x86-eightbyte-classes`.
  - vcc crashes: `dcl.fct.def.general-pretty-function-of-partial-specialization` (`value()` of an optional that is none).
  - vcc does not do it yet: `class.base.init.value-initialized-virtual` (a base with virtual bases, value-initialized),
    `sema2-constant-repeated-bases` (a pointer to a member of such a class, constant), `trivial-abi`; in a Microsoft name
    `dcl.spec.auto-trailing-return-placeholder` (a deduced return type), `ext.pretty-function-structural-argument` and
    `sema2-small-features` (the address of a subobject).
  - The assembler refuses vcc's own text: `asm-modifier-cc` (`unexpected token at start of statement`),
    `ext.clang-address-space` (`invalid symbol redefinition`).
  - The program takes `long` for 64 bits (`size_t` as `unsigned long`; write `__SIZE_TYPE__`): `gnu-builtin-assume-trap`,
    `gnu-builtin-constexpr-strings`, `libcxx-unqualified-names`, `sema2-structured-bindings`, `structured-bindings-tuple`,
    `lex.ext-suffix-of-a-concatenation`, `sema2-literal-operator-qualified-call`.
  - A bit-field wider than its type, an error in Microsoft's layout: `class.bit.wider-than-type`, `x86-eightbyte-classes`.
  - An assertion on a layout or trait fails; compare with clang for the target, then a `run-msvc` twin or a fix:
    `abi.class-types-primary-virtual-base`, `class-alignas`, `type-traits-relocatable`, and in `run-msvc` itself
    `gnu-complex-types` (`_Complex long double`), `pragma-pack-labels` (the default packing).

  *Validate:* each compiles with that command, or has a requirement line that leaves Windows out.
- [ ] **T-win-arm64-thunks vlink: arm64 Windows branches beyond 128 MB** [P].  `b` and `bl` reach 128 MB; an image with more
  code between them is refused (`pe-write.cpp`), where lld makes range thunks.
  *Validate:* `windows-arm64-image-test.cpp` links a call over a 130 MB section, and its target is reached through a thunk.
- [ ] **T-msvc-longjmp-inlined longjmp does not destroy objects inlined into the function it lands in** [P].  Both Windows
  targets: `__vccxx_handler` runs the cleanups of the frames passed, not those of the target frame, so with `void deep() { D d;
  longjmp(g, 5); }` inlined into the caller of `_setjmp`, `d` is not destroyed at `-O1` and up; clang's is.
  *Validate:* a `run-msvc` program that counts the destructors, at `-O0` to `-O3`.
- [ ] **T-expect-wrong `sema2-nullptr` expects the exit status 1, its count of wrong values** [P] (2026-12-29).
  `int *p; p = none();` with `std::nullptr_t none()` calls `none` twice, on every target; clang calls it once and
  exits 0.  `cxx/run/sema2-nullptr.expect` holds the wrong status, so the suite passes.  `sema2-bit-int.expect` is 1 too
  (`return a * a;` of an `unsigned _BitInt(16)` is not cut to 16 bits); clang exits 0 at `-O0` and 1 at `-O2`.
  *Validate:* both programs exit 0 and their `.expect` files are gone.
- [ ] **R24-167 The rest of C++ for Windows.**  Names, calls, array cookies of `x86_64-pc-windows-msvc` , class layout, virtual tables, RTTI, the initialization of variables and exceptions are made; refused are
  a throw-expression that awaits, pointers to members of classes with virtual bases,
  some places of `[[msvc::no_unique_address]]` members, and names that hold the address of a subobject or a pointer to a virtual member; all C++ for MinGW is.  SPEC-msvc-mangling.md has the
  names that are refused.  Of Microsoft's library `<cstdio>` and `<cstring>` compile; `<type_traits>` does not (a partial
  specialization per calling convention, `__vectorcall`, is one of the same type here) and `<vector>`, `<string>`,
  `<memory>` declare constructors with a calling convention before the name (`__thiscall _Lockit();`), which is refused as a
  missing type.  The static variables of some blocks have clang's
  names, not cl's, so objects of the two compilers have one each: in a function template cl counts neither an `if constexpr`
  nor its discarded branch (`t<char>`'s in `if constexpr (sizeof(T) == 1) { static int a = f(); }` is in block `?2`, here
  `?4`), and it numbers those of and after `while`, `do` and range-based `for` otherwise (`block-scope.cpp`);
  the static variables of a lambda in an inline member function have two names too (clang's as well), and the bits of a
  function's `thread_local` guard differ where cl takes an initializer for dynamic that is not, as `(int)sizeof(T3)+(true?1:mk(1))`
  and `1/ *"\1"`.  `#pragma init_seg` before a variable that code initializes is refused.
  A `__ptr32` pointer is named, sized, laid out and mangled as cl's; every expression with one in its type is refused,
  but for a null initializer and the casts of `<basetsd.h>`'s inline functions; C defines the word
  away (`driver/predef.cpp`), so its size is wrong there.  The `_Interlocked*` intrinsics (`<winnt.h>`) are not
  built in, so a program that calls one does not link.  `__declspec(dllexport)`, and `__declspec(dllimport)` of a whole
  class (`_CRTIMP2_PURE_IMPORT` with `/MD`), are refused, as is `[uuid("...")]` before a class. and
  `__declspec(uuid("..."))` of an explicit specialization without a body.
  `static` after a declaration that is not is accepted of a function at namespace scope, not of a template, a variable, or
  a function first declared by a friend or in a block, which cl accepts too (C4211).  Overloads that differ in an `enable_if` alone, `trivial_abi`
  and a `musttail` call with a class in memory are refused.
  In `runtime/seh-handler.c`: `__uncaught_exceptions()` stays one too high once a foreign exception (an access violation)
  has left a destructor that ran during unwinding, and an object rethrown with `throw;` that only a `__except` then
  catches is never destroyed (cl's is).
  *Validate:* the tests of `289b103f21`: `src/test/cxx/target`,
  `asm-shape/x64-windows-long-double-libcalls.cpp`; in `src/tests.cmake` the
  `cxx-run-O*` rows on Windows, `cxx-run-windows-O*` (under Wine) and `windows-unwind-registers-O*` (a value a landing
  pad reads is in no register the unwinder loses: C makes no landing pad there, so nothing checks it now).
- [ ] **R24-181 `#pragma comment(lib, "user32.lib")`** is ignored, in C and C++: cl and clang put `/DEFAULTLIB:user32.lib` in
  the object's `.drectve`, so a program that names its libraries so does not link here without them on the command line;
  `linker` and `#pragma detect_mismatch` likewise.  *Validate:* the `.drectve` text of an object, C and C++.
- [ ] **R24-182 `operator<` as a template argument, and `extern "C"` overloads across namespaces.**  `P<&operator< >` is kept
  as tokens and refused ([temp.names]); `extern "C" int g(S, S); namespace N { extern "C" int g(int, S); }` is accepted, where
  clang has "conflicting types" ([dcl.link]/6).  *Validate:* `cxx/run` and a `diag` case.
- [ ] **R24-183 The rest of `_alloca` and `alloca`.**  `p = _alloca;` compiles to a reference that no library satisfies, where
  clang has "builtin functions must be directly called", and `int _alloca;` and C++'s `static void *_alloca(size_t)` are accepted (Microsoft's extensions);
  an `alloca` where a variable length array is in scope is refused in C++.  *Validate:* `diag/microsoft_alloca.c`,
  `diag/sema2-microsoft-alloca.cpp`; a `cxx/run` case with both.
- [ ] **R24-187 [P] The name of a closure type in a template argument of an initializer differs from clang's.**  `cnt<decltype([](T) {})>()`
  as the initializer of a variable template is `_Z3cntIUliE_Eiv`, local, in clang and `_Z3cntIN1vIiEMUliE_EEiv` here; of a data
  member of a class template, `IN1BIiEUliE_EE` in clang and `IN1BIiE1mMUliE_EE` here, so objects of both do not share the
  function.  A lambda-expression that is evaluated there has clang's name.  *Validate:* both in `src/test/cxx/mangle`.
- [ ] **R24-188 [P] A closure type of a requires-expression in a function template takes a number.**  After
  `bool b = requires(L<T> p) { p; };` or `requires { [](T) {}; }`, a closure type of the same signature in the function is `UliE0_`,
  `UliE_` in clang, which counts none of a requires-expression; the mangler leaves out only those of a class's member declarations
  (`in_requires_expression`).  One that is used all the same must not get the name of another.  *Validate:* `src/test/cxx/mangle`.
- [ ] **R24-189 [P] A function template with a closure type in its signature is local, weak in clang.**  With
  `template <class T> using L = decltype([](T) {});`, a static counter in `template <class T> int f(L<T> *)`, called twice in one file
  and once in another, gives 2 and 3 with clang, 2 and 1 here; the names are the same (`_Z1fIiEiPDTL3$_0EE`).  *Validate:* a
  program of two files in `src/test/cxx`.
- [ ] **R24-190 [P] A closure type named through an alias template of an alias template is counted twice.**  With `LP<T>` for `L<T *>`,
  `L` naming a lambda-expression, each `LP<T>` in a function template makes closure types also where the replaced type is checked to
  be valid (`Substitution::type_requirement`, `requirement_implied`), so the next one is `UlPiE1_`, `UlPiE0_` in clang; it shows only
  when objects of both are linked.  #1730 tried twice and was closed, both worse than this.  Not counting what the check made: a
  typedef finds that closure type again, and other functions' bodies are instantiated by the check, so two had one name.  Dropping it
  after the check: `using A = L<T>;` then has its closure type at the first use, numbered after lambda-expressions written before
  that use (the names are clang's, the bodies swapped), of the class that use is in, or a crash where it is a lambda's parameter
  type; and one never used is not counted, clang counts it.  The number and the scope belong to the typedef's declaration.
  *Validate:* `temp.alias-checked-closure` (run), `closure-of-typedef` (mangle), and results, not only names, with one file from each compiler.
- [ ] **R24-191 [P] A typedef of a closure type is another type inside a generic lambda.**  In a function template,
  `using A = decltype([](T) {}); A a; [](auto p) { return same<A, decltype(p)>; }(a)` is false, true in clang.  *Validate:* `src/test/cxx/run`.
- [ ] **R24-192 [P] Closure types in a function template's default arguments are local.**  Two in template arguments there,
  `int a = cnt<decltype([](T *) {})>()`, are `$_0` and `$_1`, weak `UlPiE_` and `UlPiE0_` in clang, so two files do not share
  what they instantiate.  *Validate:* `src/test/cxx/mangle`.
- [ ] **R24-174 Names that are not clang's**, found by comparing every program of `cxx/run` with clang's symbols, on Linux
  too: a pack expansion's (`ps` missing: `...EEfpTscT_fp_E`, clang `...EpsfpTscT_fp_E`; `4ListIJDplEE` for
  `makeIJciEE`), an inherited constructor template with constraints (`S1_`, clang `S0_`), a constrained placeholder's return
  type (`Dk3Any...`).  *Validate:* `cxx-mangle-unit` cases of `mangle-unresolved-specialization-call`,
  `over.match.best-inherited-constructor-templates`, `sema2-ordering-and-friends`, `sema2-pack-through-alias`.
- [ ] **R24-178 sema2: a block's extern variable of a dependent type** (`template<class T> T d() { extern T made; return ++made; }
  int made;`) is refused, "a variable redeclared with another type": the pattern's declaration is taken for the namespace's
  variable, where a function's is declared again by each instantiation.  *Validate:* `cxx/run/block-extern-thread-local.cpp` with `T made`.
- [ ] **R24-175 arm64: a vector under 8 bytes as a parameter or result** (`typedef short v __attribute__((vector_size(4)))`) is
  refused, on Linux and macOS: clang passes it in a general register (1 to 4 bytes, on Apple's stack 4) and returns
  2 lanes of `char` in v0 widened.  *Validate:* `cxx/run/{sema2-vector-operators,vector-lane-operations*}` for arm64.
- [ ] **R24-168 What is left of the first shared C++ prefix.**  vbuild shares headers by a fork at the boundary now
  (doc/PLAN-header-sharing.md).  `share_from` in the lexer and parser and `stable-array.h`'s snapshots have no caller.
  Delete them.  *Validate:* the build, `vtest cxx-run`.
- [x] **R24-196 vbuild: compile shared files alone too, and compare.** `--verify-shared[=N%]`
  compares accepted results with standalone compiles. The generic CI suite runs full verification
  in `vtest vbuild-boundary`, including the grouped C++ run cases.
- [ ] **R24-197 vbuild on macOS.**  It has never built there (`pipe2`, `/proc/self/exe`, `st_mtim`; no job builds the
  target); header sharing adds `memfd_create`, `SOCK_SEQPACKET` and `/proc/self/status`.  *Validate:* the target in
  `macos.yml`, `vtest vbuild-boundary` there.
- [ ] **R24-162 Rules of C++98 to C++17 that sema2 lacks.**  Refused: C++98's implicit copies,
  value-initialization and explicit instantiation in another namespace, `auto int x = 3;`, a constant conversion in a
  bit-field's width.  `noexcept(p())` of a `noexcept` function pointer is false before C++17 (clang: true).  Accepted though ill-formed: return type deduction and generic lambdas in C++11.  `__is_pod` of a class
  with a base is true in C++98 too (libstdc++'s `_Rb_tree_impl<..., false>` is `true` in our names).  Of every tenth program
  of `cxx/run` with `-fsyntax-only`, 318 of 411 were taken as C++11 (the first analysis: 352), 336 as C++14 (354), 343 as
  C++17 (359), before `std::pair`'s constructors were.  *Validate:* the tests removed with the first analysis: in
  `289b103f21`, `src/test/cxx/run/{*cxx98*,*cxx03*,*cxx11*,vir-direct-many-handlers,
  explicit-instantiation-other-scope,bit-field-width-folded-new}.cpp` and the
  `-std=c++98` to `c++17` cases of `src/test/diag/cxx*`.
- [ ] **R24-163 C++ warnings that are not given**: `-Wpsabi` of vectors over 16 bytes, and extension warnings before C++11 and
  C++20.  *Validate:* `src/test/diag/{psabi_x86_vector_cxx*,cxx_new_array_class_bound,cxx_new_array_const_class_bound,
  cxx-adl-only-template-id-cxx17}.cpp` of `289b103f21`.
- [ ] **R24-164 The `cxx-sema` suite compared more than `vtest sema2` does**: declaration and expression types, name lookup,
  layouts and symbols of clang's tests, in every edition, with clang's answers in `src/test/cxx/sema/clang-*.tsv`.  sema2
  prints `-fcxx-dump=declaration-claims`, `lookup-claims` and `layout-claims`, which nothing compares now.  The review
  findings against the first analysis's code were in this file too (`git show 289b103f21:TODO.md`); what they say of the language
  is worth trying on sema2: friend access by overload, unexpanded packs, member classes defined outside their class,
  `enable_if` redeclarations.
- [ ] **R24-165 `vtest --check cxx-spec-anchors` reads the parser only.**  In `sema2/rules/` 87 functions of 40 lines or
  more cite no `[label]` and 34 comments say what clang does without `[impl.clang]`.  Fix these, then add the directory to
  `check-anchors.cpp`.
- [ ] **R24-134 [P] sema2: order and lifetime around temporaries (#1628).**  `f()[W().ar]`, `f()[p()]` and `*(f() + p())`
  evaluate the pointer operand first, since pointer + integer is stored with the pointer left ([expr.sub]/1: the first
  operand is sequenced before the second).  Not extended, so the reference dangles ([class.temporary]/6.6, /6.8):
  `auto &&b = static_cast<D &&>(static_cast<G &&>(D(6)));` and `const G &a = c ? (const G &)G(5) : z;`
  (`extended_address` stops at an lvalue).  *Validate:* a `cxx/run` program that prints the order.
- [ ] **R24-135 [R] sema2: accepted or worded otherwise than clang (reviews of #1587).**  `[x] noexcept([](int &) {}(x))`
  is accepted; `[*this] noexcept(...decltype((m))...)` and `[t]() noexcept(...decltype((t))...)` in a template are not const.
  `reference-member-default-used` has lost clang's note on the implicit constructor of `Derived`, and
  `static-member-initializer-instantiated` says "explicitly-specified" of deduced arguments.
- [ ] **R24-84 [P, reviewer] `struct C::m y;` is not checked for access**, in either analysis.
- [ ] **R24-85 [P] C: a wrong `-Wreturn-type`** where a call that does not return is inside an expression:
  `int z = ({ die(); 1; });`.
- [ ] **R24-87 [P, reviewer] Assembler errors have two level words** (`vcc: error: e.S:2: error: ...`), which editors cannot
  parse; the VIR parser reads `nsw` on a `call` as `noreturn`, and the verifier accepts `ext.8u` from i64 to i32.
- [ ] **R24-92 [P, reviewer] sema2 refuses `std::function f = [](int) { ... };`** (deduction, with libstdc++).
- [ ] **R24-93 [P, reviewer] sema2: a guide's default argument that calls a member template** of the class
  (`B = n<U...>()`) is a hard error.
- [ ] **R24-94 [P, reviewer] sema2: an exception that leaves a `noexcept` function destroys its locals** before
  `std::terminate`; clang destroys none (its parameters are left alone).
- [ ] **R24-95 [P, reviewer] sema2 instantiates destructors clang does not, or later than it**: `new A()` instantiates a
  member's destructor (and `new A{}` outside templates does not, where clang does); `delete p` of a class with virtual
  functions instantiates these; `void configure(int, Options = {});` is refused when a member of `Options` is a
  `std::unique_ptr<Impl>` of an incomplete class.
- [ ] **R24-96 [P, reviewer] sema2: an aggregate that is part of an element of a constexpr array is not seen as under
  construction** by a constructor of one of its members.
**Tests** (the gates rest on them: G0)

- [ ] **R24-19 [P] vtest suites ignore `VROOM_WORK`**, while `fetch-testsuites.sh` writes to the main checkout's `work/`.
- [ ] **vtest: `s1-acceptance` deletes `vcc`'s programs**: it runs `vtest vcc -k ...`, which empties
  `vtest-out/vcc-O2` while the `vcc` suite of the same run works there; now and then all of `vcc` then fails to link.
  *Validate:* `vtest vcc s1-acceptance`, ten times.
- [ ] **R24-49 vtest: failures that count as passes**: with several suites in one run, a failing suite whose log says
  "fetch-testsuites" becomes SKIPPED and the exit status is 0 (`suite.cpp`; `vtest --tests` is not affected); nine suites
  return 0 instead of 77 on a host they cannot run on; tests with PASS_REGULAR_EXPRESSION ignore the exit status.
- [ ] **R24-50 Tests that never run in CI**: gcc-dg and gcc-execute (no workflow fetches the gcc suite), sema2-run,
  sema2-claims, vir-diff, the package tests, and the runtime library.
  `win64.yml` is off and names a preset and scripts that do not exist.  From the second run a package test passes without
  using the new v++, since vcpkg skips a port that is already installed.  External suites without a runner: libc-test,
  csmith, yarpgen, kefir, clang's -verify tests.
- [ ] **R24-75 [R] Checks that went without a replacement**: `ar` against llvm-ar on generated members, vlink's PE output
  against lld's, no floating-point code under `-mgeneral-regs-only`, generated ABI cases for Windows, one injected error
  per valid file.  A replacement runs no clang in CI (AGENTS.md).

**Counts as tier 4: speed, clean-up and style**

- [ ] **R24-10 [P, reviewer] `delete-loops` is superlinear**: 1,000 loops 0.17 s, 2,000 loops 0.81 s.
- [ ] **R24-12 [R] sema2: `symbols_of` and `thunk_symbol`** (`lower/virtual-tables.cpp`) search all made so far.
- [ ] **R24-13 [R] `slot-colouring.cpp` can take about 256 MB** (1M instructions, 1,024 slots).
- [ ] **R24-14** `pass-table.cpp`: a stale `opt >= 2` turns zero-fill forwarding off at `-O1`;
  `dead-params-again` does not count what pointer-inductions changed; `factor-sums` may return false
  after a change; the verifier's F1 does not look at vectors in a function without FP registers.
- [ ] **R24-15** Dead code: `opt/mulconst.cpp`, 15 unused reasons in `vir/failure.h`,
  `VirbuildPassFlagFixedPoint`, `VirPassTargetFacts`, sema2's `context.access_exempt`.
- [ ] **R24-16** `codegen/gen` has several implementations of some features (atomics, aggregates): one each.
- [ ] **R24-32 Decide**: `frontend/c/replay.cpp` and `declaration-coverage.cpp` (4,500 lines, only with `VCC_DR=1`):
  turn on for `vbuild` or delete.  PCH: a suite for `src/test/pch`, or delete (doc/PLAN-pch.md).
- [ ] **R24-39 Pragma lookups scan linearly** (`parser/token-stream.cpp`): many `#pragma pack` cost quadratic time; found by
  reading.
- [ ] **R24-40 Dead C++ code**: most of `PreprocessorOptions` (`cplusplus.h`) is filled in and never read since the C++
  preprocessor went; its helpers in `driver/compile.cpp` too.
- [ ] **R24-42 Style**: `codegen/` and `arch/` have no namespace yet, and some of their enumerations are not `enum class`.

- [ ] **R24-71 [P, reviewer] No fused multiply-add but in C on arm64**: C for x86-64 with FMA and C++ for arm64 emit two
  operations where clang emits one.
- [ ] **R24-72 [P, reviewer] arm64: a `double` that lives across a call is in a stack slot, not d8-d15, when unwind tables
  are on**, as on Linux by default: the frame description of saved d registers is not written (`arch/a64/vir/function.cpp`).
- [ ] **R24-73 [P, reviewer] Loops the vectorizer leaves scalar**: byte elements, `(double)i` of an `int`, conditional
  stores, 16-bit multiplication.
- [ ] **R24-74 arm64 speed, from November, not measured since**: shrink-wrapping when one path alone has a call (about 0.5%
  of SQLite); FFmpeg took 1.70 times clang's time, worst in mpeg4 encoding and convolution.
- [ ] **R24-88 [P, reviewer] C: a long constant expression takes about quadratic time**: `int x = 1 + 1 + ...` of 8,000 terms
  takes seconds, most in `cc::constant_eval`; the C++ front end 0.03 s.
- [ ] **R24-89 [R] One ELF link at a time in a process** (`link_lock`, `ld/link-entry.cpp`), so `vbuild`'s links wait for each
  other.
- [ ] **R24-90 [R] arm64 expands pseudo-instructions twice**, for `-S` (`arch/a64/codegen/print.cpp`) and for `-c` (`obj.cpp`),
  against the decision on target tables (doc/DECISIONS.md).
- [ ] **Peak memory: the lexer's token arrays are kept after the parse** (branch `parser/token-storage`, `9e2ee4e789`): hand
  them back after a single unit's parse and lex again only when a diagnostic asks: 126 -> 115 MB on Stockfish's
  `position.cpp`, measured with the old analysis.  *Validate:* an automated test of a diagnostic after the release, and new
  numbers with sema2.
- [ ] **A heap array per token** in `frontend/cplusplus/lexer/c-token.cpp` (`OwnedArray<PreprocessingToken> fields`): a small
  stack array for the usual one to four pieces (branch `parser/token-storage`, `e925732c94`).  *Validate:* instructions
  before and after (`perf stat -e instructions:u`).
- [ ] **R24-91 No recorded speed of the C++ front end**: the script that measured it is gone.
- [ ] **R24-64 The assembler, linker and driver report through `src/diag/`** (doc/DECISIONS.md), each with a
  `diag::SourceMap` of its own; the module itself is below the preprocessor.
- [ ] **R24-65 One registry for the test aids read from the environment** (doc/DECISIONS.md).
- [ ] **R24-66 `v++ --lint` for C++**, rule by rule, each checked against clang-tidy on this tree; clang-tidy then keeps
  what vcc cannot check.
- [ ] **R24-67 sema2: `const T x{}` of nested aggregates** makes an initializer for each of its 2^N members, as clang does,
  at a dozen times clang's cost.

**Code that can go** (tier 4 too; measured 2026-12-16; line counts are source lines, checked 2026-12-24 to be still there)

- [ ] **R24-55 C optimizations on the AST that change no object**, about 2,000 lines: `codegen/opt/sibling-values.cpp`
  with `flow/values`, `tail-borrow.cpp` and the sibling part of `tail.cpp` (keep `em_tail_caller_ok`,
  `em_tail_target_ok`, `em_tail_returns_twice`), `control.cpp`, `mulconst.cpp`, and `arch/x64/codegen/dead.cpp` with its
  flow files.  With each one off, SQLite, zlib, `src/test/vcc` and GCC's torture tests give the same bytes; VIR does the
  same work.  *Validate:* one pass per commit, objects compared, FFmpeg and the kernel as well.
- [ ] **R24-56 Code nothing uses**: the AST nodes `AstNodeCallInto` and `AstNodeResultObject`, and `vcc_catch`.
- [ ] **R24-57 The C header cache costs a single compile a quarter to a third of its instructions** on small files
  (547.8 M against 381.0 M; none on SQLite) and helps only `--batch` (360 M against 594 M for 40 files): turn it off
  outside `--batch`, then decide whether 3,400 lines are worth it.
- [ ] **R24-58 One answer table for `__has_*`**: `ppdata.h`, `-x86` and `-win64` repeat each other (3,856 rows, no two
  answers differ), and C++ has two more sets, for `-E` and for compiling, which disagreed on 1,021 of 3,611 questions.
- [ ] **R24-59 VEX rows that follow from the SSE row**, 99 of 132 in `arch/x64/as`.  *Validate:* `vtest vas-obj`.
- [ ] **R24-60 C through the shared VIR library**: the owner's decision of 2026-12-08 (doc/DECISIONS.md), 13,000 to 18,000
  lines fewer by a rough estimate.
- [ ] **R24-61 x86-64's own passes to `arch/x64/vir/`**: `lane-moves`, `vector-constants`, `lane-division`,
  `float-extremes`, `load-sink`, `wide-products`, `rotate-form` and `address-sink` act on x86-64 only but are in
  `vir/pass/`.  Needs a pass list per target first (from #1574).  *Validate:* `vtest vir-shape vir-equiv`.

## Test infrastructure

- [ ] **T-gcc-optimizer-gaps  gcc-dg / gcc-execute at -O1..3** (`vtest gcc-dg -O 2`, found 2026-12-14; the suites are registered at -O0): (1) constants not folded, so the `link_error`/`link_failure_*` call survives: gcc-dg torture/builtin-cproj-2, builtin-ctype-1, builtin-ctype-2, builtin-wctype-1, gcc-execute ieee/fp-cmp-6 and fp-cmp-9; (2) `__builtin_lceil`/`__builtin_lceill` are not builtins (torture/builtin-convert-1, -2, -3); (3) torture/pr94988 aborts at -O2 and -O3 (a miscompile).  Validated by: those tests passing at -O1..3, then registering the suites at all levels.
- [ ] **T-gcc-dg-xfail  The 18 gcc.dg tests that clang passes and v++ does not** (`bug=T-gcc-dg-xfail` in the
  copies in `src/test/gcc-dg`) [C].  C23's compatible redeclared tags (`c23-tag-alias-4`, `-7`,
  `gnu23-tag-alias-1`, `-2`, `-5`, `struct-alias-2`), digit separators and `u8R` prefixes (`c23-digit-separators-1`,
  `c11-uni-string-1`), universal character names in identifiers (`ucnid-1`, `-14`), `__builtin_stdc_*` and
  `__builtin_clear_padding` (`builtin-stdc-bit-1`, `c23-tag-composite-10`), folds (`fold-cstring`, `fwrapv-2`,
  `pr19633-1`), `-mfpmath=387` (`pr37544`), `__builtin_alloca_with_align`'s symbol (`pr78468`) and
  `always_inline, gnu_inline` functions that call each other (`torture/inline-2`).
  *Validate:* `vtest gcc-dg` at every level; the fix deletes the test's copy.
- [ ] **T-gcc-dg-vir  Five gcc.dg tests that code generation refuses** [C].  A vector output of an asm
  (`pr87054`), an over-aligned slot (`torture/pr50092`), both on x86-64 alone, "a frame access outside every slot"
  (`torture/pr77768`, `torture/pr109652`) and a comparison of `long` vectors without SIMD (`pr98807`).
  *Validate:* as T-gcc-dg-xfail.
- [ ] **T-alias-retyped-store  A store that only changes the effective type is dropped** (VIR's alias rules).  In
  gcc.dg's `torture/pr107115` a `long` is read as `long long` and written back as `long`: the bytes stay, so the
  store goes, and with it what ordered the `long long` store before the later `long` load.  Valid C, wrong at
  -O1 and -O2 (exit by `abort`); clang 23 gets it wrong too.  A store of the value just loaded may be dropped
  only when both accesses have the same type tag.
  *Validate:* `vtest gcc-dg -O 1 -k pr107115`, and an entry in `doc/CODEGEN-miscompiles.md`.
- [ ] **T-c-delimited-escapes  `\u{...}`, `\N{...}`, `\x{...}` and `\o{...}` in C's character and string literals** (`src/frontend/c/literal.cpp`; C++ has them): clang's extension, what stands for the escape now is not its character.  Validated by: a run test with each, and `-E` stringizing one.
- [ ] **T-bisect-followups `-fvir-bisect-*` and the libstdc++ lookup, from PR 1396's review.**  The bisect counter is keyed
  by function name (two functions of one name on a thread share it: reset it per function run); the name is
  truncated to 129 bytes; slot promotion counts a slot before `fields_find` rejects it.  `libstdcxx_for_triple`
  takes integer GCC versions only (not `11.2.1`) and the first triple that has one (clang takes the highest).
  *Validate:* a serialized `--batch` test with limit 1; a symbol longer than 129 bytes; a driver test with a
  dotted GCC directory.
- [ ] **T-review-1396 Open CodeRabbit points of PR 1396 (each checked as valid or likely).**  A union-like destructor
  specification from subobjects (`unary-expression.cpp` ~1459); `new T` without initializer in a
  requires clause lacks clang's `pi` (`expressions-written.cpp` ~1010); a pointer/array member variable template
  without `static` inside a class template is not rejected (outside one it is); packages: installs ignore the manifest baseline
  (`--classic`), a rebuilt v++ does not invalidate installed vcc packages, the reference triplet does not select
  clang, the install is no fixture of the smoke tests; docs: AGENTS.md and HOWTO-project-bringup.md vcpkg setup
  directories and `PORT[tests]`.  *Validate:* a case in src/test/cxx/run per constructor point, ctest on a fresh
  build tree for the packages.
- [ ] **T-packages-openttd C++ defects found building openttd with v++.**  openttd builds and passes
  (`packages.openttd.x64-linux-vcc`, debug and release, and `packages.nlohmann-json-tests.x64-linux-vcc`).  Still wrong: a member
  template's requires-clause naming the class's own pack (`cons<const Es &...>()` in `tuple`) may mangle the bound types
  (`DpS3_`), clang `DpRKT_` (constraint_rebind does not rebind packs).
  *Validate:* a cxx-run case (the mangled name against clang's).
- [ ] **T-packages-libstdcxx v++'s default C++ library, libstdc++, does not compile Stockfish (as of the review).**  Its headers are found as
  clang does (db61d8928b).  The stop at `bits/ostream_insert.h:98` ("the rules of [temp.dep.candidate] are not
  implemented yet") is fixed by 5c4f7abf33 (`src/test/cxx/run/enumeration-operator-declared-after-template.cpp`); the Stockfish
  sources were not rechecked since.  The Stockfish port still uses `-stdlib=libc++` (`packages/ports/stockfish/portfile.cmake`).
  *Validate:* remove the flag from packages/ports/stockfish/portfile.cmake and `vtest --tests -R packages.stockfish`.
- [ ] **T-vlink-strip-all vlink's `-s` keeps the globals' `.symtab`.**  `-s`/`--strip-all` (b2 links its own
  engine with it, `packages/ports/boost-tests`) drops the debug sections and the local symbols; lld drops
  `.symtab` and `.strtab` whole.  *Validate:* a `vlink-opts` case, the loaded image and the section list as lld's.
- [ ] **T-vtest-review Follow-ups from CodeRabbit on #1395 (vtest on macOS).**
  (1) `--failed` keeps earlier failures only when it selects them: a filtered
  run without it drops the others from `build/vtest-failed` (collect.cpp
  `failures_record`; load the record independently of the selection).
  (2) Snapshot suites (`diag`) return before `-x` and `failures_record`, so
  `-x` and `--failed` do not apply to them.  (3) `--coverage` credits triples
  before the case passes (vir-roundtrip, vir-run-check, dwarf): stage per case
  and merge on success; check the corpus file's write and close.  (4) The
  object checkers (object-check.cpp) trust vcc's own objects: no bound on a
  malformed section-name table, DIE tree, line-table counts or FDE records,
  and no `Object` owner that frees.  *Validate:* each fixed with a case in
  src/test/check or the suite's own selftest.

- [ ] **T-vtest-more vtest (src/bin/vtest) and the harnesses.**  New work is a
  `vtest suite` (AGENTS.md).  The C suites run as `vtest suite` (gcc, tcc, inline, alias, gcc-dg, gcc-execute).  Left: (1) the arm64 harnesses: `vcc-ctests.py` still
  runs the aarch64 modes and the macOS asan/tsan entries; vtest runs arm64 itself (`VTEST_QEMU=1`),
  and `vcc-abi.py` and `vcc-eh.py` are gone (`vtest abi`, `vtest eh`); (2) what vtest does not give
  yet: several programs per test (`vcc-abi.py` had caller and callee compilers differ), libc++
  and `-pthread` linking (the deleted `cxx-run.py`, `cxx-thread.py`, `cxx-json.py`),
  libc-test's make graph (its Python driver was deleted 2026-12-14); the run arguments and
  stdin of the deleted `vcc-small.py` and `vcc-c90.py` are `vcc-args:` and `vcc-stdin:` in vtest now.  C++ exceptions need the unwinder, which
  vtest registers per image already; (3) Vtest's loader runs an ifunc's resolver for its
  IRELATIVE relocation, as ld.so does, and runs thread-local storage programs as processes of their own
  with the C runtime around them (the runner's own TLS block sits where the
  image's would).  Memory: 6 threads peak near 0.9 GB (was 3.8 GB: vlink kept
  every file it mapped; zeroed job regions keep 256 KB, `VTEST_KEEP_KB`).
  (4) `vcc/x86_pcmpstr` takes 2.3 s at -O2 (was 3.7 s;
  clang 3.2 s): one function of 16 000 blocks gets 514 loops unrolled, and each
  one ended in an editor `finish` whose canon renumbers the whole function
  (60%; batched since, below); the whole `vtest build` is 2.7 s on 6 threads.
  From review of the harness port: vtest build's per-compile limit (`vcc-timeout`) is checked after the compile, not enforced (a job on the pool cannot be killed);
  the harnesses of tests.cmake read the default tool directory, not -DVCC_OUT; test-runtime-oracle.py (now `OracleTests` in `src/scripts/test-vcc-ctests.py`) checks plan() not vtest_run().
  vtest's loader, from review: `atexit` callbacks of host libc run only at native exit (run them before the finalizers);
  `_exit`/`_Exit` should skip finalizers and the stdio flush; an ifunc resolver runs before the signal and timeout
  handling (a looping resolver hangs the run); a test that closes both stdout and stderr needs a restart of the runner
  (stdio's flush state is not only the FILE bytes).
  2026-12-24: `unroll_run` unrolls all the loops of a round that share no block in one edit (900
  loops over `int l[8]` in one function: 0.8 G instructions at `-O2`, 14 to 21 G before).  Left: a
  loop with early exits has an edit of its own (900 of them 52 G), since that edits the blocks it
  leaves to.  Validated by that count and `vtest vir-equiv`.

- [ ] **T-vtest-review-1467 Review points of PR 1467 left open (vtest, SEP-3 S1-S3).**  Each is valid and outside that PR's follow-up: `test compile|syntax` kinds select the build stage in `suite-vcc.cpp` (`spec.kind` is parsed and ignored); `parametrize` rows in ABI sources (`suite-abi.cpp` builds row 0 only); expected and actual bytes of a diagnostic snapshot mismatch kept in the archive (`snapshot_compare`); `--program=process` refused for suites that are not `native_c`, and enforced on macOS and Windows; a lost run detected when a `build.tsv` row exists; the tool identity of an archive and `vtest`'s own path without `/proc/self/exe` (macOS, Windows); `--break build-crash` through the per-case argument rewrite; one active-judge slot per concurrent judge above 128 workers and replay files that name a case twice (`check.cpp`); one verdict label for terminal and archive; pytest node ids: a path resolved through the suite's declared ids (`abi` directories, `canon/x.vir` against `dom/x.vir`), `PATH::ID` restricted to the path's files, a node kept with its suite in a multi-suite run, `--node` with `--replay`; `--replay` order and repeated ids for native suites (`case_selected` keeps collection order).  Validated by: a suite run for each, as in `src/bin/vtest/suite-s1-acceptance.cpp`.

- [ ] **T-darwin-vtest vtest on macOS (arm64-apple-macos), native.**  `vtest [-j N] [-O L]` runs every suite
  the host can run (a child `vtest NAME` each, one line per suite, logs in `build/vtest-all/`; a suite that
  needs another host or a corpus is skipped); `vtest --tests --preset macos` runs it.  Images are linked by vlink's Mach-O
  linker (`-lc`, no crt files; `libvcc.a` beside the tools is added by the linker itself, members only for symbols
  left undefined: `___truncsfbf2`, `___divsc3`, `isnanf`) and run by an in-process loader in a forked child
  (`bin/vtest/macho-run.cpp`: __TEXT in a MAP_JIT mapping, chained fixups against libSystem, no exec, because macOS
  checks each new file's signature at its first launch, 30 ms and more; images with thread-local storage or an
  unknown import are exec'd, `VTEST_EXEC=1` execs all).  Every suite passes at
  `-O2` (2026-12-27), clang's own tests (`sema2`, `cxx-mangle`) too; what does not
  apply says `skip when=os:darwin` in its source, and `NAME.darwin.expect` is what clang prints there.  Single-threaded `vtest` is still ~250 s, against a 30 s goal: `dwarf` (73 s), `vir-roundtrip`
  (69 s) and `cfi` (58 s) spawn llvm-dwarfdump or a child per case, `stress` 13 s, `cxx-prefix` 8 s, `cxx-run` 11 s
  (2.9k programs: 1.7 ms build, 1.8 ms fork and run each).  Two suites that compare against Linux output are xfail on that host as a whole (`darwin_gap`).
  Not ported: the asan and tsan macos entries (still `src/scripts/vcc-ctests.py`).

- [ ] **T-darwin-reserve `reserve-test`'s `low_limit` case under macOS CI.**
  `src/test/common/reserve-test.c`'s `low_limit` sets `RLIMIT_AS` to 256 MiB
  then expects a later 64 GiB `port::vaddress_reserve` to still succeed
  (Linux: the kernel only charges touched pages against `RLIMIT_AS` with
  `port/reserve.h`'s on-demand mapping).  On macOS `RLIMIT_AS` is not
  enforced by the kernel at all, so the test's assumption does not hold
  there; the `unit-common-*` tests should skip `reserve-test` on Darwin (`.github/workflows/macos.yml`)
  until the test either checks Darwin's actual (non-)enforcement or is
  rewritten to assert something that holds on both.  Validated by: the skip
  reason naming this item; done when the test instead passes for a reason
  verified against Darwin's actual `RLIMIT_AS` behaviour, not a skip.
- [ ] **T2 ABI cases from a generator.**  `vtest abi` holds hand-written cases, judged against clang's checked-in
  results.  Random signatures with a fixed seed, like GCC's `struct-layout-1`, would give breadth.
- [ ] **T4 Must-diagnose tests**: programs where only "vcc fails with an error mentioning X" is required, for
  cases whose message is not settled; a vtest suite, promoted to `diag` once messages match.
- [ ] **T6 Object-level assertions**: a vtest suite whose sources carry `CHECK-RELOC`, `CHECK-SECTION` and
  `CHECK-NOT-SYM` lines, for PIC, TLS, CFI, section groups and branch ranges.
- [ ] **T7 Assembler corpus**: `clang -S` of the test sources assembled by clang and by `vasm`, byte for byte (3,035 of
  3,035 on 2026-11-09, by a script that is gone), and a table of every mnemonic and operand form.
  `vtest vas-obj` has 222 files.
- [ ] **T8 Linking against lld**: arm64 has no suite that compares images; `vlink-opts` and `vlink-dyn` are x86-64.
- [ ] **T9 more fuzz targets** (`src/test/fuzz/`): `fuzz-cc` (front end on pp
  output, `-fsyntax-only`), `fuzz-emit` (front end + emit to a buffer; with
  csmith/yarpgen programs as a differential oracle under qemu), `fuzz-as`
  (assembler text), `fuzz-elf` (ld `parse_obj`/`add_archive`, objcopy
  `elf_open`, nm on raw bytes), `fuzz-ar`.  Each with `regress/<target>/`
  replayed by `cmake --build --preset vcc --target fuzz-regress`.
- [ ] **T10 Random programs**: csmith and YARPGen programs with a checksum, clang's result recorded, as a vtest suite;
  failures reduced into T1 tests.  Acceptance: 24 h per generator without a mismatch on both targets.
- [ ] **T11 Driver tests**: a table of command lines with exit status, output files and message, also for options that must
  be refused.  R24-24 to R24-28 would each have been a row.
- [ ] **CPython 3.13 on x86-64 Linux** (2026-11-12) [P]: refused the MMX and SSE packing and saturation builtins, and lacked
  three mimalloc helpers and `_mm_pause` at link time (inline functions' linkage).  Not tried since.
  *Validate:* a vcpkg port that runs `make test`.
- [ ] **T13 More real programs with tests of their own**, each a port in `packages/`: lua, zlib/zstd/xz round trips,
  musl with libc-test, CPython, SQLite's TCL suite.  There: SQLite, FFmpeg, Stockfish, OpenTTD, nlohmann/json,
  V8, PostgreSQL, Skia, WebKit.
- [ ] **T13a web-platform-tests on WebKit** (2026-12-25).  `js`, `wasm`, `dom`, `encoding` and `url` ran on the engine
  that `webkit-wpe[minibrowser]` builds: 3,016 tests, 1,416,046 of 1,422,838 subtests pass.  Not compared with a clang
  build of the same port yet, so what fails may be WebKit's or ours; two of the stops were read in the source and are
  WebKit's.  Not looked into: `css/css-display/display-contents-svg-tspan-child-character-positions.html` stops
  responding every time, and the scrolling thread crashed once in `CoordinatedSceneState::flushPendingState`.  The
  rest of `css` has not run.  Pages over HTTPS need glib-networking's TLS module as a shared library, which the
  triplets build static.
  *Validate:* every subtest that passes with clang passes with `v++`, run by the port.
- [ ] **T14 the kernel runs, not just boots.**  KUnit built in
  (`CONFIG_KUNIT=y` plus the common suites, run at boot, TAP on the
  console), compared with the clang build's TAP; then kselftests and an LTP
  subset in the Debian guest (syscalls, mm, sched, loopback net); the
  modules kernel booted with `modprobe` of a sample of modules; a debug
  config (`PROVE_LOCKING`, `DEBUG_ATOMIC_SLEEP`) that catches bugs like the
  `scoped_guard` double unlock.
- [ ] **T15 Code quality as numbers**: size and executed instructions of a fixed set of programs against clang `-O2`,
  recorded per commit.  The scripts that did this are gone.
- [ ] **T16 coverage of vcc itself.**  Build vcc with
  `-fprofile-instr-generate -fcoverage-mapping`, run all suites, and list
  `frontend/c/` and `codegen/` branches no suite reaches; each gets a targeted T1 test.
  This, not the number of packages built, says when testing is enough.
- [ ] **T17 Debian, sampled, last.**  A full archive rebuild mostly tests
  the front end ("it built" says little about wrong code; most packages
  have weak tests; Debian's clang rebuilds found mainly front-end
  rejections), and needs Linux user space (PIC/PIE, shared libraries, glibc
  headers, Tier 3).  So in steps: (1) front end only, `v++ -fsyntax-only` +
  `vcc-sema.py layout`-style checks over preprocessed sources (from a clang
  build) of the ~500 C packages highest in popcon; (2) build +
  `dh_auto_test` for ~100-200 packages with good tests (coreutils, grep,
  sed, gawk, bash, openssl, curl, libxml2, glib), the clang build as
  reference; (3) the whole archive only if (1)-(2) still find bugs at a
  rate that justifies it.
- [ ] **T20 clang's `-verify` tests for C** (C, Sema, Preprocessor, Lexer, Parser): a vtest suite over recorded clang
  verdicts.  2026-11-10: 412 of 1,841 passed.
Order once Tier 1 is clear: T10 (finds most wrong code per hour), T2's
generator, T14 KUnit, T15 static sizes, T13, T16, T17 after PIC/PIE.

## Left over from closed items

- [ ] **A local struct's volatile bit-field loses its accesses at -O2** in the
  default lowering and in C: `struct { volatile int a:3; int b; } s = {v, 2};
  return s.b;`.  Validate: a case in `src/test/volatile`
  (`vtest volatile`; the Python harness is gone).
- [ ] **-fvir-cxx=on may lose sibling calls**:
  `sibling-calls-references.cpp` was weakened (`set_two`, `as_moved` made
  `always_inline`) when the direct builder inlined only such calls; the VIR
  inliner now inlines small plain `static inline` ones.  Validate: the test
  passes with those attributes removed.
- [ ] **The VIR inliner ignores recursion groups**
  (`virbuild_inline_callee` rejects only the caller itself), against
  `doc/PLAN-vir-inline.md`'s "no inlining within a group"; a prebuilt
  function has no AST body for `codegen_recursion_group`, so the groups come
  from the saved VIR.  Validate: two small mutually recursive functions keep
  their calls to each other (`src/test/vir-shape`).
- [ ] **-fno-inline does not stop the VIR inliner** (clang's option).
  Validate: `src/test/vir-shape/inline-direct.cpp`'s calls stay with it.
- [ ] **C++: a cast between variably modified pointer types skips the bounds
  its type-id writes**: `(void)(int (*)[m++])p` with `p` an `int (*)[n]`
  leaves `m` (clang increments it), in both lowerings.  The Conversion node
  does not say that the type was written.  Validate: a cxx-run case.
- [ ] **C++: leaving a handler by goto or break destroys what is around the
  try block before the exception** (the lowering to C: `__cxa_end_catch` is a
  cleanup at the jump itself; clang ends the catch first).  `goto *&&label`
  out of a handler is rejected until then.  Validate: a cxx-run case where
  both destructors record their order.
- [ ] **C++: a scope's destructors run before its `cleanup` functions** in
  the default lowering; clang interleaves them in reverse declaration order.
  Validate: a scope with a class object, then a `cleanup` variable.
- Atomic vector types are not supported by the front end.
- arm64: no outline atomics (`-moutline-atomics`, clang's Linux default).
- Darwin: variadic vector arguments.
- Assembler: `.loc` rows in a subsection > 0 out of address order,
  `-fdebug-compilation-dir`.
- Warnings not modelled as clang: parts of -Winteger-overflow,
  -Wunused-variable/-function/-value, -Wconstant-conversion,
  -Wliteral-conversion, -Wbitfield-constant-conversion, -Wextra-tokens,
  -Winvalid-pp-token, `#pragma GCC warning` from `_Pragma`; assignment to a
  multi-component swizzle.

## Tier 1: silent wrong code

- [ ] **arm64: `-fpatchable-function-entry` is accepted and ignored.**
  Implemented for x86-64 only (`pfe_n`; `-fcf-protection`, `-mfunction-return=`
  and `-mretpoline-external-thunk` are x86 options).
  *Validate:* a function's nops and `__patchable_function_entries` against
  clang's.

- [ ] **C++: asm operands that C takes** [P]: every `__int128` in `"r"` or tied, `"=A"` for a 16-byte type, and 12 tied
  inputs in one statement on x86-64 ("more asm operands than registers").  *Validate:* `cxx/run/asm-tied-values.cpp`
  without its `__cplusplus` exclusions.
- [ ] **C: a global register variable other than the stack pointer** [P] (`register unsigned long s asm("x18")`): the
  declaration is accepted, a use is an error ("not supported by the shared code generator yet").  *Validate:* a read and a
  write of `x18`, against clang's code with `-ffixed-x18`.
- [ ] **asm labels of block-scope externs and after a use** [P].  clang reports `conflicting asm label` for
  `extern int q asm("q1")` and `asm("q2")` in two functions, which vcc's C front end takes; C++ takes a
  label given after the function's first use.  *Validate:* `src/test/diag/c_asm_statement_checks.c` and
  `sema2-asm-statement-checks.cpp`.

- [ ] **A job that fails inside `pp_open` keeps its region set** (CodeRabbit on
  jdahlin/vroom#1234).  Any `job_fail` there (a region or arena that cannot be
  had, an allocation in `header_cache_signatures_get`) longjmps past
  `pp_close`, so the set never returns to its pool (and the signature buffer
  leaks).  Needs cleanup of a partly opened preprocessor, not `pp_close`.
  *Validate:* failing allocations: the pool's size stays flat.

- **`_Atomic` arguments clang passes by accident of its lowering** (review of #1690): C, `ms_abi`: a whole `_Atomic` record is
  spread over one position per member in clang (`_Atomic(struct { int a, b; })` takes `rcx` and `rdx`, the next argument is in
  `r8`), one position here (`x64w_classify`).  C++ refuses, on System V, an `_Atomic` vector of up to 4 bytes or of
  `__int128` as an argument or result; as an argument also one of 8 bytes (clang: 16 bytes of the stack once the registers
  run out) and one of several registers (clang splits it there)
  (`PassingRules::atomic_vector`).  C has no `_Atomic` vectors; C++ refuses `va_arg` of an `_Atomic` vector.
  A union of a `__float128` with a member that reaches the second eightbyte (`double b[2]`, `long b[2]`, a vector) is in
  two eightbytes of SSE here, as in GCC; clang puts the first in a general register, and loses data in its own calls through
  `...`.  Kept.
  *Validate:* each side compiled by clang, linked with the other by vcc.

## Tier 3: features general C needs

### Codegen (`src/codegen/`)
- [ ] **`preserve_none`; `preserve_most` and `preserve_all` on Windows x64.**
  `preserve_most` and `preserve_all` are the function definition's (arm64 and
  x86-64 System V save the registers clang does; a call is compiled as any
  other, which a caller may).  `preserve_none` passes arguments in other
  registers: both front ends refuse it and answer `__has_attribute` 0, as for
  the other two on Windows x64.  The attribute is not part of
  the function type, so a pointer of one convention to a function of the other
  is not diagnosed, and a caller does not keep values in the kept registers.
  *Validate:* `vtest abi` (`preserve_most`, done).
- [ ] **arm64: boolean vectors at calls** [C++].  An argument of up to 32 bits
  is built for Linux.  Not yet: for Apple (packed on the stack), a larger one,
  and a result (clang returns a lane to a register).
  *Validate:* `cxx-run/vector-to-boolean-vector` without its `__APPLE__`.
- [ ] **Windows x64: packed boolean vectors at calls** [C].  clang passes an
  `ext_vector_type` `_Bool` vector of N lanes on the Microsoft convention one
  lane per argument position (results through a hidden pointer, the bits
  packed), as it does for System V; `src/arch/x64/codegen/abi-win64.cpp` passes it
  as one by-reference vector.  `src/test/abi/packed_bool`, `packed_bool_4096`
  and `packed_bool_variadic_fixed` are `vcc-xfail-win64`.
  *Validate:* the Windows x64 run of `src/test/abi/packed_bool*` XPASSes
  (`vcc-abi.py` is gone: `vtest abi`); remove the markers.
- [ ] **Windows x64: MS bit-field layout of a packed record with `:0`** [C].
  `tcc/95_bitfields_ms` TEST 6 (`__attribute__((packed))`, `int x:12, y:4, :0,
  :4, z:3`): clang starts the unit after `:0` at the byte where the previous
  unit ends, vcc aligns it to the type (`src/frontend/c/record-layout.cpp`); found
  by the former `vcc-win64.py` (gone; a vtest suite to be written).
  *Validate:* the Windows x64 run of `tcc/95_bitfields_ms` passes without the
  `skip` line of its source.
- [ ] **Windows x64: `-c` without text for the frame and sections** [P].
  `v++ -c` for the target encodes records directly but hands the `.def`
  records, sections/COMDAT, `.seh_*`, data and strings to the TU's assembler
  as text items (as x86-64 ELF does for its directives); the `coff_section`,
  `elf_reg` + `coff_class`, `coff_seh_*` calls of obj.h could take them
  directly.  *Validate:* the Windows object comparison (`vcc-win64.py --objcmp`,
  gone) stays 2105/2106; emit time
  per TU drops.
- [ ] **`-g` on `.S` sources: clang's file names and rows** [C].  vasm/vcc
  write MC's assembler debug information for a `.s` byte for byte (but the
  producer), and follow cpp line markers in the text they are given; for a
  `.S` clang assembles a temporary file named by `-main-file-name` and its
  rows follow the preprocessor's markers into included files, vcc's `-c x.S`
  path hands the assembler text whose rows are the `.S` file's own lines.
  *Validate:* `clang -g -c x.S` = `v++ -g -c x.S` but DW_AT_producer for the
  vas-corpus `.S` files (a new mode).
- [ ] **vasm -g: `.symver` symbols after the debug sections' symbols** [C].
  MC creates the `.symver` names in the ELF writer, after the
  `-g`-generated sections; vasm registers them at the directive.
  *Validate:* `vtest vas-obj` `symver.s -g` XPASSes (remove its xfail in suite-vas-obj.cpp).
- [ ] **Windows x64: clang's `.debug$S` with `-g`** [C].  clang's `-g -S`
  for MinGW also writes a CodeView `.debug$S` (S_OBJNAME, S_COMPILE3 with
  its version); vcc writes only DWARF (assembled, it is clang's text either
  way, so objects compare equal).  Nothing reads it for MinGW.
  *Validate:* decide whether to write it; then a `vtest dwarf` check.
- [ ] **Windows x64: stack-protector failure path** [T].  The guard and
  `-lssp` match clang (`src/test/win64/stack_protector.c`; its driver rows were
  in the former `vcc-driver.py`, a vtest driver suite to be written); a smashed canary reaching `__stack_chk_fail` is not tested (where
  the canary sits relative to an overflowed buffer differs from clang's
  layout).  *Validate:* a test that overwrites the canary slot itself and
  exits through libssp's message, compared with clang's.
- [ ] **Windows x64: the x86 SIMD intrinsic headers** [C].  vcc's own
  `src/headers/x86/` has only what MinGW-w64's `windows.h`/`malloc.h` reach
  (`x86intrin.h`, `emmintrin.h`, `xmmintrin.h`, `mm_malloc.h`, `cpuid.h`: the
  vector types, fences, pause, clflush, MXCSR, rdtsc, cpuid); no `immintrin.h`,
  no SSE/AVX arithmetic intrinsics, so `<intrin.h>` (which includes
  `pmmintrin.h` and the rest) does not compile without `-resource-dir`.  The
  WIN8 projects are configured without them (FFmpeg `--disable-asm`).
  *Validate:* `vcc-diff.py --win64` with vcc's headers on the intrinsic TUs
  (`intrin.h`, `-march=haswell`) and a test calling SSE2/AVX2 intrinsics
  under Wine against clang's build.
- [ ] **Windows x64: `<tgmath.h>` and `<stdbit.h>`** [C].  Neither MinGW-w64
  nor `src/headers/freestanding/` has them (clang's resource directory has
  `tgmath.h`; C23's `stdbit.h` neither).  *Validate:* a `src/test/vcc` case per
  header compiled for x86_64-w64-mingw32 without `-resource-dir`.
- [ ] **`-fcommon` and `__attribute__((common))` are ignored** [C].  vcc
  emits a tentative definition as `.bss` (`B`) on every target where clang's
  `-fcommon` or the attribute gives a common symbol (`C`), found in WIN8's
  vnm comparison; a program that defines the same tentative variable in two
  TUs and relies on `-fcommon` fails to link.  *Validate:* `vnm` of a TU with
  both shows `C`, as clang's, for ELF and COFF; a two-TU test links with
  `-fcommon`.
- [ ] **`-coverage` is accepted and ignored** [C].  zlib's Makefile builds
  `infcover` with `-coverage`; clang instruments and links the profile
  runtime, vcc compiles normally (the program runs, no `.gcda`).
  *Validate:* either an error ("unsupported option") or gcov-compatible
  counters; decide which.
- [ ] **Windows x64: FFmpeg with NASM, SQLite's TCL suite** [T]: only the C fallbacks and a SQLite without its test
  runner have been run.  *Validate:* the `packages/` ports for a Windows triplet.
- [ ] **PIC/PIE** [P]: done: `cc_options.pic` from the driver (PIE the hosted
  default, `-fno-pic`), `sym_needs_got` (`src/arch/a64/vir/calling-convention.cpp`) as clang:
  `-fPIC` every default-visibility non-static symbol, `-fPIE` those not
  defined in the TU, hidden/protected direct, calls direct; checked by
  `vtest pic` (GOT relocations vs clang per mode).  Left: T8 (a
  shared library + executable run under qemu), the vDSO.
  *Validate:* T6 (`ADR_GOT_PAGE`/`LD64_GOT_LO12_NC` for extern data under
  `-fPIC`, none for `static`/hidden); T8 link a shared library + an executable
  using it, run under qemu-user; kernel vDSO built by vcc and boot test.
- [ ] **ELF TLS** [P]: done as clang's defaults: local-exec for a symbol
  defined in the TU, initial-exec for the others, TLSDESC under `-fPIC`
  (`I_TLV` with `cond` = model, x0 = the address), `.tdata`/`.tbss`
  "awT"; relocations checked by `vtest pic` (`test/pic/tls.c`),
  run by `test/vcc/tls_static.c` (`test/rt` sets `tpidr_el0`).  `-ftls-model=` and
  `tls_model()` as clang (the attribute over the option, the default if
  stronger; `test/pic/tls_model.c`).  Left: local-dynamic proper (now
  TLSDESC per symbol, clang uses `_TLS_MODULE_BASE_` for local symbols), the
  register choice (always x0/x1, clang allocates).  `-ffunction-sections`/
  `-fdata-sections` done (ELF, `.text.f`/`.data.d`/`.tbss.t`...; static
  locals are named after vcc's symbol, `.bss.x.N`, clang `.bss.f.x`;
  `test/vcc/data_sections.c`).
  *Validate:* T6 (relocs per model); T1 run under qemu with the runtime's
  TLS setup (`test/rt` start.S sets `tpidr_el0`); T3 already has TLV.
- [~] **CFI / `.eh_frame`** (and Darwin compact unwind) [P].
  `-fasynchronous-unwind-tables` default on hosted Linux.  ELF done: the
  printer writes `.cfi_*` (CFA = x29 + 16 after the frame record, the frame
  record and callee-saved registers), `-c` goes through the text and the
  assembler's `.eh_frame` (as `-g`).  *Validated:* `vtest cfi`
  1393/1393: one FDE per function covering it, `.text` unchanged, every
  frame function's last row CFA=W29+16 with W29/W30 saved.  Darwin: `vtest
  cxx-target` `macho-unwind`.  Left: the
  direct object path (-c with unwind tables goes through the text), an
  unwinder run (T3 `unwind.c`: no unwinder in the freestanding qemu runtime).
  *Validate:* T6 (`.eh_frame` present, `llvm-dwarfdump --eh-frame` valid
  for every function); T3 `unwind.c` (`_Unwind_Backtrace` from a deep vcc
  call chain lists every frame; a C++ exception thrown through vcc frames,
  built with clang++ for the C++ part).
- [ ] **DWARF** (`-g`): line tables first, then variables/types.  (Line
  tables done for ELF: `-g` takes `-c` through the printer text and `as_run`;
  a row per statement start (none for blocks/case/labels, none for `{`
  without a prologue, as clang), `.file 0` the main file, a v5 CU with
  low/high pc.  `vtest dwarf`: 1377/1377 verify, `.text` unchanged by
  `-g`, `-c` = clang -c of `-S`; rows clang lacks (136 files) are ifs clang
  -O0 folds.  Subprograms and types are emitted since (doc/PLAN-debuginfo.md
  has the rest).  Left: Mach-O; direct objects.
  Windows x64 (WIN6): DWARF 4 by default as clang, `-gdwarf-2..5` on every
  target, COFF unit ranges for functions outside `.text`; Linux keeps the
  `.text`-only pc range, so `-ffunction-sections -g` functions are outside
  the unit there (llvm-symbolizer finds no unit for them).)
  *Validate:* T6 (`llvm-dwarfdump --verify`); `llvm-symbolizer` maps
  addresses to the right lines for `test/vcc`; later a scripted lldb
  session (break at file:line, print local).
- [ ] **FP vectors** (`float32x4_t`), **`"w"` asm operands**, **16-byte
  atomics** (`src/frontend/c/atomic-wide.cpp` is the libatomic fallback for
  wider objects; the 16-byte native path is unchecked), **128-bit overflow
  builtins**, **HVA** (`hfa_walk`, now `src/arch/a64/codegen/abi.cpp`).
  (`__atomic_fetch_nand` is done: `test/vcc/atomic_nand_minmax.c`.)
  *Validate:* one T1 file each (`neon-float.c`, `asm-w.c`,
  `atomic128.c`, `ovf128.c`); T2 for HVA/half HFA.
- [ ] **Stack protector, BTI/PAC (`-mbranch-protection`), `-pg`,
  `-fpatchable-function-entry`**; `-finstrument-functions` is parsed but
  unused in codegen.
  *Validate:* T6 (canary load/check, `paciasp`/`bti c`, `__fentry__`
  call, nops + `__patchable_function_entries`); T1 for a canary-smash
  detection under qemu.
- [ ] **`__builtin_elementwise_fma` without FMA** (C++, x86-64).  Of `float`
  or `double` it is an error ("needs target feature fma") unless the function
  has the feature; clang calls `fmaf` or `fma` then.  sema2 does so for `long
  double` (`VectorLowering::x87_scalar`); it needs to ask the function's
  features.  *Validated by:* a `cxx/run` program without `-mfma`.
- [ ] **Stack frames of large functions** (found running V8's `mjsunit`,
  2026-12-23).  V8's parser built by vcc nests 245 functions in its default
  984 KB of stack; `mjsunit/maglev/regress-569376794-1` needs 250 (it passes
  with `--stack-size=1200`).  `ParseStatement`'s frame is 736 bytes with
  sema2; clang's was not measured.  *Validated
  by:* that test in `d8` with its default stack.

### Front end (`src/frontend/c/`)
- [ ] **Runtime-behavior warnings by reachability** (clang's DiagRuntimeBehavior): in a
  function body clang defers `-Wconstant-conversion`, `-Warray-bounds`, shift and division
  warnings and drops those in code its CFG finds unreachable.  vcc approximates with
  `c->dead` (constant `if`/`?:`), so it still warns after `return`/`break`, in `while (0)`
  bodies and under `v && 0`.  Queue them per function and filter by the flow walk of
  `-Wreturn-type` (`src/frontend/c/return-path.cpp`), which would mark reached statements.
  *Validate:* test/diag case with each form; `vcc-sema.py warn` stays 879/879.
- [ ] **C23 / per-TU `-std`** [P] (partly done: per-TU keyword map `kwmap` (C23 spellings ->
  GNU keywords; true/false/nullptr/constexpr), `#if true`, digit separators through a
  translated copy (lex_file_digit_separators_remove: `-E` and `#x` print them without the `'`, clang keeps them),
  test/vcc/c23_keywords.c, c99_ids.c; C23 `auto` type inference and strict `-std=c11` without
  `typeof`/`asm` keywords (D5.5, test/diag/c23_auto.c).  Left: `u8'a'` (one token only in C23: the lexer
  cache needs a per-mode entry, which would also give exact separators), nullptr_t,
  constexpr checks, `typeof_unqual`, `enum : type`, `= {}`, `[[...]]` standard
  attributes.  (`_BitInt` is done: `src/frontend/c/bitint.cpp`; `#embed` is
  done: `src/frontend/pp/embed.cpp`.)
  *Validate:* T1 `c23-*.c` with `vcc-flags: -std=c23`; T4 that the same
  keywords are identifiers under `-std=c99` (`int bool = 1;`).
- [ ] **`_BitInt` remaining operations and targets**: Linux x86-64 and arm64
  now support scalar widths above 128 through limb objects, while preserving
  the existing 1–128-bit paths. Wider arithmetic, integer conversions,
  comparisons, bit-fields, generic counts, constants and replay are covered
  by independent expected values. The declared maximum width is 8388608;
  runtime validation covers selected widths through 7001, not every width.
  x86 wide ABI checks use Clang cross-calls. Clang 23 rejects native ARM types
  above 128 bits, so ARM wide ABI checks use explicitly documented ordinary-C
  aggregate proxies; they are not native Clang wide-integer ABI verification.
  Linux wide integer/floating conversions use full-width magnitude and one
  nearest-even rounding, or exponent/significand decoding with truncation
  toward zero. Exact IEEE probes cover 129, 193, 310, 500 and 7001 bits in
  six x86 formats and five ARM formats; dynamic rounding is not implemented.
  Vector elements wider than 128 bits and switch bounds outside signed
  128-bit representation remain explicitly unsupported.
  Runtime support on other targets remains incomplete.
  *Validate:* `vtest bitint` and `vtest contracts`,
  existing
  `test/vcc/bitint_constants.c`, `bitint_runtime.c`,
  `bitint_compound_padding.c` and `test/abi/bitint/`.
- [ ] **x86-64: loops clang and gcc run 2 to 16 times faster**: 256-bit vectors, conversions and counts of bits in lanes, a 16-byte `memcmp` (`doc/RESEARCH-x86-tuning.md` has all of them, by gain).
  Validated by: that document's kernels timed again, and an `asm-shape` test for each.
- [ ] **arm64: the largest and smallest of an array stay scalar**: if-conversion leaves a maximum kept in a
  loop parameter a branch there (TSVC s314, s316), so the vectorizer never sees its select; `smax`,
  `umin` and their kind, once a loop is known to go on lanes.  Validated by `largest` and `smallest` of
  `src/test/cxx/run/vectorized-reductions.cpp` in `-fvir-vectorize-report`.
- [ ] **Strided accesses are vectorized a lane at a time**: `a[2 * i + 1] = a[2 * i] + 1` is
  1.5 times faster with clang, which loads whole vectors and shuffles; ours has a load and an
  insert for each lane, so `strided_lanes_pay` (`vir/pass/vectorize.cpp`) leaves the loop scalar.
  The review of #1589 measured this loop faster on our lanes too, at every alignment of the code
  (0.95 to 1.06 cycles an element, scalar 1.10 to 1.60); the first measurement found them equal
  (0.24 ns), and `o[3 * i] = a[2 * i] * 2` slower on lanes or equal.
  Validated by `residue` of `test/vcc/vir_vector_stride.c` in `vir-x86`'s `vectorized` list.
  Where every field of a record is taken, x86-64 has whole vectors since 2026-12-28; left are a
  record with a field that is not read (`test/vir/pass/vectorize/keep-todo-records-field-missing.vir`),
  three fields, and arm64 (`ld2`, `ld4`, `uzp1`: VIR's `vshuffle` has no lowering there).
- [ ] **The smallest of an array by `fminf` is one chain**: which zero is the smaller is left open and a NaN is
  skipped, so the order is free, and clang keeps four vectors of eight points (2 cycles a point on
  Zen 5 for the bounds of 2,000 points; ours 6 as pairs, `loop-pairs`, and 4 one by one).
  Validated by the bounds of 2,000 points timed against clang.
- [ ] **A `do` or `goto` loop over an array behind `if (n > 0)` stays scalar**: the vectorizer reports no loop at
  all for it, where the same body as a `for` is vectorized.  Adobe-C++/loop_unroll's
  `test_do_loop_unroll_factor<1, int>` takes twice clang's cycles for it.  Validated by a `vir-vectorize` case and
  that function's cycles.
- [ ] **`__builtin_expect`, `[[likely]]` and `[[unlikely]]` do not reach the generated code**: VIR's `brif` has the
  flags and the layout reads them, but no front end sets them.  Validated by an asm-shape case where the unlikely
  side of a loop's branch is out of its line.
- [ ] **Many loops in one function are slow to compile** (review of #1589, not reproduced since):
  5,000 loops take 16 to 30 s, two thirds of it in `branch_unrolling::loop_contents`; loops nested
  1,000 deep take 1.9 s for 0.5, in `motion_apply` (`vir/pass/loop-motion.h`), which walks all
  values once for each preheader.
- [ ] **`-g` changes the code of nested loops**: `.text` differed in 4 of 8 random programs (review
  of #1589, not reproduced since).  Validated by `.text` with and without `-g`.
- [ ] **C: an `always_inline, target("avx2")` function passed by its address to an `always_inline`
  wrapper is an error** in a caller without AVX; clang calls it (review of #1589, not reproduced
  since).  C++ does: `cxx/run/always-inline-target-by-address`.
- [ ] **`x < 1.0` with a quiet NaN raises no `FE_INVALID`** with strict floating-point exceptions
  (review of #1589, not reproduced since).
- [ ] **`-mstrict-align` on arm64 only keeps the optimizer from widening**: `merge-stores` and
  `pair-stores` respect it, but the lowering copies a 4-aligned `struct { int a, b, c, d; }` with
  `ldr x16`/`str x16`, and an 8-byte load of claimed alignment 1 is one `ldr`, at every level
  (clang: pieces no wider than the alignment).  `aggregate-copy` and `slot-copies` make such pieces too.
  *Validate:* an asm-shape test of a struct copy, a `memcpy` into a `long` and a `memset`, each at
  alignments 1, 4 and 8, with and without the option.
- [ ] **Strict floating environment for wide integer casts**: Linux wide
  integer-to-float lowering currently constructs nearest-even bits and does
  not raise inexact/overflow flags. Accepting `-frounding-math` or
  `-ffp-model=strict` only disables selected fast-math transforms; it does
  not establish dynamic-rounding or exception support. Do not claim strict
  floating-environment conformance for these casts.
  *Validate:* convert volatile unsigned `_BitInt(193)` `(1 << 53) + 1` to
  double under all four `fesetround` modes and check `fetestexcept`:
  upward must produce `0x1.0000000000001p53`, while nearest/downward/toward-zero
  produce `0x1p53`, all with inexact raised. Also test signed values and
  destination overflow. The current default-mode Clang 23 cast likewise
  ignores the environment; its `-frounding-math` wide cast fails in the
  backend, so use exact IEEE expectations rather than that failed oracle.
- [ ] **Builtins**: doc/PLAN-builtins.md; `src/scripts/vcc-builtins.py` lists clang's that vcc does not know;
  `known_gaps` of `src/bin/vtest/suite-builtin-consistency.cpp` the inconsistencies.
- [ ] **T-cxx-ms-abi  `ms_abi` functions in C++** (x86-64): sema2 refuses the attribute `ms_abi`, and has no
  `__builtin_ms_va_list`, `__builtin_ms_va_start`, `__builtin_ms_va_copy` or `__builtin_ms_va_end`; the C front end
  has them all.  On arm64 neither has: C refuses the builtins and has no type, and `__has_builtin` of them
  is 0, where clang's is 1.  It needs the convention of a variadic `ms_abi` function there, and `cc::valist_is_ms`
  and `va_arg` for its list.  *Validate:* a run test that sums a variadic `ms_abi` function's arguments, and
  `vtest builtin-consistency` without its `known_gaps`.
- [ ] **T-cxx-neon-fp16  `__builtin_neon_vaddh_f16`, `__builtin_neon_vsubh_f16` in C++** (arm64): sema2 has neither, and the C front end
  takes them without `+fp16`, where clang says that they need it.  *Validate:* `vtest builtin-consistency` without its `known_gaps`.
- [ ] **SVE in the front end**: `arm_sve.h` has what PostgreSQL's popcount uses.  Left: tuples, the other element types, `_m`
  and `_z` forms, operators on sizeless vectors, sizeless arguments and results (refused), and a check that an
  intrinsic is called in a function with `target("+sve")`.
- [ ] **General object-size provenance** [P]. The Linux milestone on base
  `9d022c3` handles strict-flex levels 0–3, declared subobjects without padding,
  minimum mode 3, stable `counted_by` pointer fields (dynamic modes 0–2), and
  direct immutable inline pointer parameters. Volatile pointer/base expressions
  stay unknown without reads. Five unchanged GCC cases (`pr101836_1/2/3`,
  `pr39343`, `pointer-counted-by-8`) and permanent regressions cover this scope.
  Still missing: general control-flow/alias provenance, transitive inline
  bindings, `alloc_size` inference, and dynamic side-effecting expressions.
  Do not infer a whole allocation from a known subobject or treat unknown as
  known. Full S4 and non-Linux targets remain separate gates.
  *Validate:* unity and file-by-file builds; own x86/ARM runtime suites;
  `vtest gcc-dg` on those five sources; strict-flex 0–3, volatile/null-base and
  raw allocation probes; kernel `vcc-sema.py run` and `batch` (887 TUs).
- [ ] **Blocks (`^{}`)** for Darwin headers.
  *Validate:* T3 compile programs including `<dispatch/dispatch.h>` and
  calling a block.
- [ ] **Fixed limits** (struct members now 1M; flat declarator operators use
  growing arena buffers with a 1M resource budget; genuinely nested declarators
  remain stack-guarded). Flat labels parse iteratively into flat AST lists;
  large switch duplicate checks use a sorted interval sweep. GCC's unchanged
  10,000-pointer and 100,000-case tests compile on Linux x86-64 and ARM64.
  Remaining limits include 16 nested anonymous members (`find_member`) and
  256 K&R parameters.
  *Validate:* `flat_declarators_labels.c`, stress `pointer-10k` and
  `case-labels-*`; GCC `limits-pointer.c` and `limits-caselabels.c`;
  excessive pointer storage and genuine expression nesting fail cleanly.
- **C++: a constrained friend's symbol.**  A friend with a trailing
  requires-clause in `A<int>` is `_ZN1AIiEF1fES0_iQLb1E` for clang
  ([abi:mangling-member-like-friend]), `_Z1f1AIiEi` for vcc.  Validate:
  `cxx/run/class.friend-default-argument-constrained.cpp` without its
  `cxx-run-symbols-differ`.
- **C++: a static member template's definition of another type.**
  `struct S { template<class T> static long v; }; template<class T> int
  S::v;` is accepted (`sema/template/variable-template.cpp` compares the
  parameters only).  Validate: a `test/diag` case.
- **C++: `extern template` of a static member template's specialization
  before the template's definition.**  The `template int S::v<int>;` after
  that definition is refused: the specialization made by the declaration
  has to be completed.  Validate: a `cxx/run` case.
- **C++: -Wunused-variable at namespace scope, -Wunused-const-variable and
  -Wunused-but-set-variable.**  Only the variables of blocks are reported
  (`rules/statement/unused-variable.cpp`); a unit's needs the names in template
  bodies nothing instantiates, which are not analysed.  Validate: a
  `test/diag` case with clang's text.
- **C++: members of an `extern template` class are never inlined.**  Clang
  instantiates them above -O0 and inlines them without emitting them
  (available_externally); here a use is always a call (`TemplateRules::define`,
  `Lowering::variant_symbol`), so libc++'s `std::string` members are too.  The
  back end has the notion already (`codegen_symbol_is_inline_only`).
  Validate: an `asm-shape` case at -O2 whose call is gone and whose symbol
  is not defined, and compile time before and after.
- **C++: a compound literal of a class is an lvalue here, a prvalue in
  clang** (`S &r = (S){1};` accepted, `S &&r = (S){1};` rejected).  The
  prvalue needs `constexpr int *n = X{1, 2}.a;` refused first (accepted
  today), or the same line with `(X){1, 2}` becomes accepted too.
  Validate: both forms against clang, constant-expression-cxx11.cpp:1681.
- **C++: default arguments per scope.**  Two namespaces' extern "C"
  declarations of one function with defaults: a call that needs them is
  refused (an entity has one set).  Keep a set per declaring scope and
  pick it by the call's lookup.
- **C++: constant evaluation's pinned temporaries.**  Each loop iteration
  rescans the ones earlier iterations pinned (quadratic); end each once.
  Check: a constexpr loop binding `const int &r = 4;` 20000 times.
- **C++: `typeid` of nested glvalues.**  An operand of a polymorphic class is
  analysed twice, so nesting is exponential.  Check: 20 levels of
  `typeid(*((void)typeid(...), &b))` in `noexcept` compiles at once.
- **C++: an unused static const member's ill-formed initializer.**
  `template<class T> const int A<T>::x = T::bad; A<int> a;` is rejected;
  clang does not instantiate the unused member's definition
  (`member-definition.cpp`, `judged`).  Validate: a `cxx/run` case.
- **C++: friend access by a template's name alone.**  The types of a
  namespace-scope function template declaration get a friend's access by
  namespace and name (`class-specifier.cpp`, `friend_function_head`), so
  `template<class T> void f(T, C::I);` beside a friend `f(T)` is accepted
  (clang: private).  Match the friend template's signature.  Validate: a
  `test/diag` case.
- **C++: an overrider's exception specification is not checked.**
  [except.spec] (C++14 /5): `struct B { virtual void f() throw(int); };
  struct D : B { void f() throw(double); };` is accepted, deferred or not
  (a type declared later in the class).  Validate: a `test/diag` case.
- **C++03: a returned local is not moved through a converting rvalue
  constructor.**  `B f(A a) { return a; }` with `B(A&&)` (clang's extension)
  is rejected: the first overload resolution as an rvalue is made only for
  a move constructor (`statement/jump-statement.cpp`).  Validate: a cxx-run
  case with `-std=c++98`.
- **C++: the standard's examples vcc gets wrong.**  `vtest cxx-spec
  -v` records 8 wrong examples of n4861 where vcc's verdict is not the
  standard's (`src/test/cxx/spec/n4861/results.tsv`: `[class.inhctor.init]` 2,
  `[basic.namespace]` 1, `[format.formatter.spec]` 1 (two lines), and
  `[module.interface]` 4 and 6), and 17 refused; the older count of 31 (26
  accepted error lines, 5 rejected valid examples) is fixed but for these.  *Validate:* the example's lines pass,
  `--check` then `--bless` in the fix's commit.
- **C++: bound reference binding through converting constructors.**  The first
  front end overflowed its stack on Skia's bentleyottmann (1cdd55d5): binding a
  temporary made by a converting constructor picked the same constructor again.
  When [dcl.init.ref] to converted temporaries lands, bound or detect the cycle.
  Validated by `old-converting-bind` and Skia's Contour.cpp.
- **C++: lazy class template instantiation** ([temp.inst]/2).  `template_type`
  instantiates a class specialization at every non-dependent template-id;
  only a specialization's head defers it (`declaring_specializations`).  So
  `template <class T = void> struct plus { T g(const T&) const; };
  plus<void> *p;` is rejected ([dcl.ref]: reference to void), and an explicit
  specialization after such a use is refused ([temp.expl.spec]/7).  There is
  no single completeness check to hook: the sites test the class's `size` or
  `defined` themselves, and each needs a non-const `complete_class(c)` that
  calls `define_class_outside`.  Sites that report an error:
  `member-access.cpp:366`, `base-clause.cpp:343`, `initializer.cpp:572,1056`,
  `assignment-expression.cpp:277`, `delete-expression.cpp:106`, `offsetof.cpp:111`,
  `constructor.cpp:2119,2154`, `translation-unit.cpp:439`,
  `structured-binding.cpp:306,494`, `name-lookup.cpp:764,830`; the const
  helpers `size_of_type`, `alignment_of_type`, `literal_class`.  Sites that
  answer a silent "no" for an undefined class, where a missed call is wrong
  code: `implicit-conversion-sequence.cpp:233`, `operator-candidates.cpp:158`,
  `cast-expression.cpp:428,592`, `pointer-to-member-conversions.cpp:80`, `pointer-to-member-operator.cpp:99`,
  `iteration-statement.cpp:457`.  Lowering must refuse a used class left undefined.
  *Validate:* the repro above and a pointer/reference to a specialization
  whose members are invalid accepted as clang does; `vtest cxx-run`,
  `vtest gcc` unchanged; the libc++ header count.
- [ ] **C++: libc++'s hidden member templates are default in clang** [C].
  Visibility attributes, `-fvisibility=` and `-fvisibility-inlines-hidden`
  follow clang (done 2026-11-28: a declaration's own attribute, the nearest
  class's or namespace's, inline functions, template arguments' types, the
  virtual tables' and type_info objects' class; `vtest pic`,
  `src/test/pic/visibility*.c*`).  Left: a small file using `<map>`,
  `<memory>` and `<vector>` against libc++ gives 16 of 257 symbols DEFAULT in
  clang++ and HIDDEN in vcc, with or without the flags: specializations of
  member function templates marked `_LIBCPP_HIDE_FROM_ABI` (also by
  `#pragma clang attribute`), such as `allocator_traits<...>::construct`,
  `unique_ptr`'s constructors and `__tree::__find_equal`.  The same forms
  written by hand are hidden in both, so the rule clang applies is not
  found yet.  A static executable links the same.
  *Validate:* the file's symbols = clang++'s (a reduced case in `src/test/pic`).
### Preprocessor and lexer (`src/frontend/pp/`, `src/frontend/lex/lex.cpp`)

- [ ] **[P] The C front end keeps an identifier as it is written**: `int \u00e9; int f(void) { return é; }` does
  not find `é`, `\N{NAME}` is part of an identifier whether or not a character has the name, and `-E` prints it as
  written where clang prints the character.  (C++: `IdentifierTable::intern_written`,
  `Lexer::check_extended_characters`.)  Validated by a run test in C.
- C preprocessor, found moving C++ onto it (2026-12-18): `-Wcomment`'s
  "multi-line // comment" (a `//` comment ending in a backslash) is not
  diagnosed, and a use of a name `#pragma GCC poison` named is not an error
  ("attempt to use a poisoned identifier"; only "poisoning existing macro" is
  warned).  The old C++ preprocessor did both.  Validated by clang's
  Lexer/ and Preprocessor/ poison tests through `bench/vcc-verify.py` (that runner is gone).
- [ ] **Output modes**: `-CC` (comments in macro definitions and arguments,
  `//` as `/* */`) and `-traditional-cpp` are rejected with an error.
  *Validate:* `src/scripts/vcc-diff.py text` (bytes, not tokens) for `-E` with and
  without `-P`.  (`-E -P` text done: clang's spacing (leading space,
  AvoidConcat), indentation to the expansion column, MoveToLine's blank lines
  and file-change newlines, `#line` as a file change, assembler `#` lines
  re-spaced as tokens; a header guard counts once the file is complete, as for
  `-H`.  `-C` done: comments printed as clang's comment tokens, dropped in
  directives, skipped groups and macro arguments.  Line markers
  (`-E` without `-P`) done: GNU `# N "file" 1/2/3/3 4` as clang's
  FileChanged/WriteLineInfo, `<built-in>`/`<command line>` (its line: the
  predefined macros + 3), `./` for `-include` from the current directory,
  extern "C" system directories (`/usr/include`, the SDK's), `#line`, up to
  8 newlines before a marker; `src/scripts/vcc-diff.py lines` 912/912.  The
  predefined macros now match clang's `-dM` outside the kernel's flags too
  (Linux PIE/CFI defaults, C23 char8_t/%B, Darwin -fshort-wchar and
  -mgeneral-regs-only).
  `src/scripts/vcc-diff.py text` and `textc` (-C) 912/912,
  `src/test/fuzz/pp-diff.py --text` on regress/pp and the seed corpus.)  (`-M`/`-MM` done: see Depfiles;
  `-H` done: `src/scripts/vcc-diff.py hdr` 912/912, header cache off under `-H`;
  `-dD` done: `src/scripts/vcc-diff.py dd` 910/912, predefined macros in clang's
  order from `predef_order_*` (gen-ppdata-order.py); the two left are the
  vDSO's cpp runs, which clang gives `__PIC__`/`__PIE__` and the CFI macro
  (no -fno-PIE there): PIC/PIE item.)
  (`-dM` done: `src/scripts/vcc-diff.py dm` is byte-identical to clang on all 879
  C TUs.  Open: on kernel `.S` files clang's `-dM` leaves out macros defined
  after a point in the headers (strchr.S: all of linux/linkage.h onwards)
  although `#ifdef` sees them; not understood, so `dm` skips `.S`.)
- [ ] **Blocks (`-fblocks`) in code**: sema2 analyses a block literal and a call of a
  block; lowering refuses both (`ext:clang_blocks`), and `__block` and
  `^ int (int x) { ... }` are refused before.  Validate: a run test linked with a
  Blocks runtime.
- [ ] **Predefines for other flags**: `-m32`, `-fstack-protector*`, `-fsanitize=*`, `-fexceptions`, `-fopenmp`, `-fblocks`,
  `-mbranch-protection` and `+sve` define nothing, on purpose where vcc does not implement them.
  *Validate:* a vtest suite, `v++ -dM -E` against clang's recorded answers for targets and flags.
- [ ] **Hard-coded paths**: Homebrew LLVM 23.1.4 resource dir
  (`src/include/frontend/pp/predef-data.h`, line numbers moved), CommandLineTools
  SDK (same file), multiarch dir (`src/driver/searchpath.cpp`).  Discover at run time (`xcrun --show-sdk-path` once,
  cached; resource dir relative to the vcc binary).
  *Validate:* T11 on a machine/CI image with only Xcode, and after moving
  the install prefix.
### Assembler (`src/as/as.cpp`, `src/arch/a64/as/enc.cpp`)
- [ ] **AdvSIMD** [P]: done: integer 3-same (mul/mla/mls also by element,
  sshl/ushl, smax/smin, sabd/uabd), compare with #0, neg/abs, FP 3-same and
  by element, FP compare (#0.0 too), FP 2-reg misc (frint*, conversions,
  also the scalar `scvtf d0, d0` forms), `fmov` vector immediates, long/wide
  (s/u mull/mlal/mlsl/abdl/abal/addl/subl/addw/subw and the 2 forms),
  shll/sxtl/uxtl, xtn/sqxtn/uqxtn/sqxtun, shrn/rshrn, usra/ssra/urshr/srshr/
  ursra/srsra, uaddlv/saddlv, mvni, `movi d`, ld2-ld4/st2-st4 and lanes,
  ldpsw (`src/test/vas/simd-ops.s` vs llvm-mc).  Left: FP16 vectors,
  saturating arithmetic (sqadd, sqdmull, ...), pairwise FP, crypto beyond
  AES/SHA, by-element forms of the long ops, ld1r variants.  *Validate:*
  `vtest vas-obj` (`vas-enc.py` and `vas-corpus.py` are gone).
- [ ] **SVE/SVE2/SME in the assembler** [P].  What clang generates assembles (`src/test/vas/sve.s`).  Left: SVE2
  non-temporal gathers, widening and narrowing, histogram, crypto; SME.
- [ ] **x86-64 forms that clang takes and `vasm` refuses** (review of PR 1673): `vpmovsxbq` and `vpmovsxwq` in VEX form,
  `vblendmpd`, the AMX instructions, `vcvt*`, `vsqrt*`, `vpabsd` and `vpopcnt*` with a `{1toN}` operand, `vpermq` and
  `vpermpd` by an immediate with a writemask or into a zmm or ymm16 and up, `vdbpsadbw`, `movd` between `%xmm`
  registers (AVX10.2).
  *Validate:* `vtest vas-obj`.
- [ ] **Scalar and one-form VEX instructions with wrong operands**: `vaddss`/`vaddsd`, `vmovhlps` and `vphminposuw` of ymm
  registers, and `vpermq $1, %xmm1, %xmm3`, are accepted.  *Validate:* `src/test/vas/x86-refused.s`.
- [ ] **VEX operands that `vasm` takes and llvm-mc refuses**: 814 of 12,160 forms of the 160 names (registers of two
  widths or a general register with an instruction of two operands: `vmovaps %xmm1, %ymm2`, `vpmovmskb`, `vsqrtps`,
  `vblendvps`, `vcvtpd2ps (%rax), %ymm2`, which llvm-mc encodes with a zmm source).  Three-operand rows have
  `x64_vex_widths`.  *Validate:* `src/test/vas/x86-refused.s`.
- [ ] **Assembler directives**: `.arch` and `.cpu` do not gate instructions.  *Validate:* `vtest vas-obj`.
- [~] **Mach-O syntax** `@PAGE`/`@PAGEOFF`/`@GOTPAGE…`/`@TLVPPAGE…`: `v++ -c x.s`
  for a Darwin target reads Apple's dialect (`macho_dialect_translate`, the inverse of
  emit's `darwin_text`: sections, `L` labels, `.zerofill`/`.tbss`/`.comm` log2
  alignment, NEON `op.T vA, vB` and `mov d0, v1[1]`) into the Mach-O writer
  (commons now as Mach-O commons).  *Validated* (by `vcc-darwin-s.py`, since removed): v++ -c of
  vcc's -S is byte-identical to the direct object (1447 tests; not
  branch_far.c, whose text has no relaxation); `--clang`: clang's -S assembled
  by v++ runs as clang's own assembly (1432 tests); `vasm --target=arm64-apple-*`
  writes the same Mach-O object as v++ -c.  Left:
  `.cfi_*` is dropped: no compact unwind (`__LD,__compact_unwind`) in vcc's
  Mach-O, neither direct nor from text.
### Linker (`src/ld/`) and binutils
- [ ] **ELF input**: symbols with SHN_XINDEX are refused; no `fuzz-elf` target and no test with 70,000 sections.
- [ ] **Crashes on ordinary inputs** [P]: no script.  (Fixed: a script
  without `.symtab`/`.strtab`/`.shstrtab` places them as orphans, as lld;
  `/DISCARD/` of a merge section (`.comment`): `isec_osec`.  Both found by
  `VCC_LD=build/src/vlink src/scripts/vcc-ctests.py --no-cache`, which links every
  test with vlink: 1750/1750; with `VCC_LDCMP=1` each test is linked by both
  and vlink's loaded image (objcopy -O binary) must equal lld's: 1750/1750.)
  *Validate:* T8 cases `no-script`, `discard-comment`.
- [ ] **vlink options**: left `-rpath`/`DT_RUNPATH`, `--sysroot`.  *Validate:* `vtest vlink-opts` per option.
- [ ] **vlink dynamic output**: executables and `-shared` work on x86-64 (`vtest vlink-dyn`).  Left: `-shared` on arm64,
  which `v++` refuses (`driver-link-shared-a64`) and vlink without a script writes a file with no `.dynsym` and exits 0 (lld makes a library), so that
  `vlink-dyn/interposed_imported.x86_64.c` is x86-64's alone; general- and
  local-dynamic TLS in shared objects and against their symbols; versioned
  references (`foo@V`); `--gc-sections` with shared objects.
- [ ] **vlink exports, what lld does besides**: `--exclude-libs` and `--defsym` are unknown options; a symbol that a linker
  script defines is not in `.dynsym`, with `-E` neither; no error for a hidden or local definition that a shared object
  refers to (lld: "non-exported symbol"); a shared object without a soname, named by its path, is `DT_NEEDED` by its
  file name (lld: the path as given); `--as-needed` keeps a library that only a weak reference uses; what a library
  leaves undefined and no input defines is no error without `--allow-shlib-undefined`; a weak undefined symbol of an
  executable is not in `.dynsym` (lld: it is, and the loader looks for it); a `local:` name of a version script that
  is not defined is silent (R24-151).  A hidden weak reference behind the shared object that defines the name, with a
  strong one before it, is an error here and in GNU ld; lld makes it null.  *Validate:* `dyn` cases of `vtest vlink-opts`.
- [ ] **vlink relocations on arm64**: GLOB_DAT for imported symbols, TLS in shared objects, MOVW_*, CONDBR19, TSTBR14 and
  PREL32 to an undefined symbol.  *Validate:* T8.
- [ ] **Dynamic linking**: `.dynamic`, `.dynsym`/`.dynstr`, `.gnu.hash`, PLT,
  `DT_NEEDED`, versioning, RELR, `PT_INTERP`, `PT_GNU_RELRO`,
  `.eh_frame_hdr`, reading `.so` inputs (`src/ld/dso.cpp`).
  *Validate:* T8 (shared lib + PIE executable against glibc's or musl's
  `.so` in a sysroot; run under qemu-user; `llvm-readelf --dynamic` diff vs
  lld); kernel vDSO linked by vlink and boot test.
- [ ] **Linker script**: MEMORY / `=fill` (`src/ld/script-statements.cpp`),
  PHDRS, file patterns, EXCLUDE_FILE, mixed SORT, INSERT/INCLUDE/VERSION,
  headers-not-in-segment (the script code is `src/ld/script-*.cpp`; the old
  `ld/ld.c` line numbers are gone).
  *Validate:* T8 per construct vs lld.
- [ ] **`--icf`, `--build-id` modes (`src/ld/option-parse.cpp`), erratum
  843419, SHT_REL (`src/ld/input-sections.cpp`)**.
  (`--gc-sections` is done as lld's MarkLive: `src/ld/section-gc.cpp`.)
  *Validate:* T8.
- [ ] **`vlink -r`** output differs from lld's.
- [ ] **macho.cpp**: DWARF dropped (`src/platform/darwin/macho.cpp`),
  `LC_BUILD_VERSION` fixed at 11.0.
  *Validate:* T3 (`ld64 -dead_strip` removes an unused function;
  `dwarfdump` / lldb line lookup; `-mmacosx-version-min=14.0` in
  `otool -l`); `vtest abi` for `pragma_weak` on the host (its xfail goes).

### Driver (`driver/`)
- [ ] **Real projects by the link drivers**: `v++ x.cpp -o x` works on Linux,
  macOS (`link-darwin.cpp`) and Windows, and CMake accepts `v++`.
  *Validate:* T11: an autoconf project (e.g. GNU hello) configures and builds
  with `CC=v++`, tests pass, on aarch64 Linux and macOS.
- [ ] **Options accepted and ignored** [P] (`driver/cmdline.cpp`): those of clang's that change the result
  (`-fsanitize=*`, `-flto`, `-ftrapv`, `-coverage`, `-fopenmp`, ...) are warned about
  (`driver/unimplemented-options.cpp`); `-mcmodel=large`, `-mretpoline`, `-fsanitize-coverage=`,
  `-fsplit-stack` and `-falign-functions=` are still silent (an unknown `-f` is an error and an unknown `-W` a
  warning, as clang's: `driver/clang-options.h`).  Every option is implemented, ignored with a written reason, or an
  error.  *Validate:* T11, with a table made from clang's option list.
- [ ] **Vectors of `long double`** [P]: clang keeps the lanes 10 bytes apart (LLVM's `<2 x x86_fp80>`), GCC 16; v++ refuses a
  lane, and a class that holds one as a parameter or a result.  libc++'s `experimental/simd` tests need them.
  *Validate:* the port `llvm-tests`' check-cxx: `experimental/simd`.
- [ ] **Unknown `-f` options are accepted**: `-fno-enforce-eh-specs` (GCC's) and `-fnonsense` compile without a word;
  clang refuses them ("unknown argument"), and configure scripts ask that way what a compiler has (LibreOffice's
  takes the first for supported).  *Validate:* T11 rows, exit status 1.
- [ ] **`-Xclang -verify`** works in both languages (`frontend/pp/verify.cpp`), with `-verify=PREFIX,...` and
  `-verify-ignore-unexpected[=LEVELS]`; its own reports are clang's words.  Of libc++'s 613 `.verify.cpp` tests 237
  passed at first: the rest want clang's wording of a message, or a warning vcc does not have (`nodiscard`,
  `deprecated`).  LibreOffice's three CompilerTests (`o3tl/qa/compile-*.cxx`,
  `sal/qa/rtl/strings/compile-oustring.cxx`) are still left out of `packages/ports/libreoffice`.
  *Validate:* libc++'s tests in `packages/ports/llvm-tests`, and that port with them in.
- [ ] **Missing**: `-save-temps`, and the queries that need no input: `-dumpmachine`, `-dumpversion`,
  `-print-search-dirs`, `-print-prog-name=`, `-print-file-name=` ("no input file"; libtool's configure
  asks for the third and then uses its own list).  (`-v`, `-###`, `-shared`,
  `-l`/`-L` and `-Wl,` are in `src/driver/link-linux.cpp` and `cmdline.cpp`.)
  *Validate:* T11 rows.

## Tier 4: quality

- [ ] **T-integer-address-modes An address computed as an integer uses fewer addressing modes.**
  `*(int *)((unsigned long)g + d * 4)` takes a `shl` that `g[d]` folds into the scale (x86-64), and two
  accesses at `x + 12` and `x + 16` a `lea` each.  arm64 folds the constant (`asm-shape/a64-integer-address-offset.c`)
  but not an index.  The other folds match `ptradd` only; they may look through `i2p(add)`, since nothing reads
  provenance behind them.
  *Validate:* `asm-shape` cases for both.

- [ ] **arm64 computes `fmin` and `fmax` with two compares and two selects** (`vir/pass/math-calls.cpp`):
  clang has one `fminnm`.  `fmin(+0.0, -0.0)` is +0 here and -0 with clang; C11 F.10.9.2 allows
  both.  Validated by an `asm-shape` test with `fminnm` and `fmaxnm`.

- [ ] **musttail's limits** [P].  `musttail` is a jump or an error
  (`codegen/musttail.cpp`).  Refused: arguments on the stack (x86-64: more than
  the argument registers, or a vector wider than the ISA's registers), results
  returned in memory, arm64 arguments passed by reference to a copy, builtins
  (Windows x64 jumps too: `src/test/win64/musttail.c`).  Other calls in tail position are sibling calls
  where the frame's address cannot have got out (doc/OPTIMIZATION.md), never at
  `-O0`.  C++ claims `__has_cpp_attribute(clang::musttail)` on x86-64 Linux
  only: there every stage of Skia's raster pipeline (sse2, ml3, ml4) and of
  skcms jumps, but `start_pipeline`, `stack_checkpoint` (which call) and
  `just_return`, `stack_rewind`, skcms's `store_*` (which return).  arm64 is
  unchecked: the C++ front end does not yet compile Skia's or skcms's NEON
  code.  Skia built at `-O0` relies on `musttail` alone, as with clang.
  *Validate:* the same objdump check for arm64, then claim it there.

- [ ] **T-c-vla-member  A variable length array in a struct** [C].  `struct S { int a[n]; int b; } s;`, a GCC
  extension, is accepted and laid out as if the array were not there: `sizeof` and the members after it are
  wrong, and writes to it run over the stack.  clang refuses it ("fields must have a constant size"), and so
  should vcc.
  *Validate:* a `diag` test of the error; `vtest gcc-dg`: the five tests that name this item; `vtest gcc`: `20020412-1`, `20040423-1`, `20041218-2`, `20070919-1`,
  `pr41935` and `pr82210` say `stage=compile why=` instead of this item (as do `20040308-1` and `align-nest`,
  which pass today).
- [ ] **T-c-range-designator  The initializer of `[A ... B] = E` runs once per element** [C].  With `++c` for
  `E` the elements differ and `c` is counted too often; GCC evaluates `E` once and copies it (clang does not
  compile a non-constant one).
  *Validate:* `vtest tcc`: `90_struct-init` turns from xfail to XPASS.

- [ ] **T-ipa-constants  IPA constant propagation.** A static function's parameter that every
  call passes the same constant is that constant in the body (clang's IPSCCP,
  gcc's IPA-CP), noinline functions included: `__builtin_constant_p` of it is 1
  and branches on it fold.  VIR inlines once-called statics (walker,
  `fn_once`); calls it keeps see nothing of their arguments.
  *Validate:* `vtest inline`: `gcc/gcc.dg-ipa-pr92497-1` and `-2` turn from xfail to
  XPASS (their `xfail` lines go).

- [ ] **Error recovery**: parse errors recover per block, struct body, for
  header and TU, missing closers as clang (first
  error at clang's place 95.3 %); left: parameter lists: `f(a; )` (clang's
  "unexpected ';' before ')'"), broken attributes (`__attribute__(( (x))`),
  clang's "expected expression" for `4(` (vcc: "called object type 'int' is
  not a function"), "extraneous ')' before ';'" after a builtin's name, the
  remaining `fatal()` sites one by one; mutants with more follow-on errors
  than clang 4.8 % (goal 5 % reached).
  *Validate:* `test/diag/` cases with several independent errors, exact
  clang output (`vtest diag`; `vcc-diag.py` is gone).
- [ ] **Diagnostic details**: columns on `##` and invalid directives, `#line` file names ignored, nested macro notes (one
  level today), typedef names in messages (`'size_t' (aka ...)`), conversion warnings in unreachable code, the static
  initializer check missing under `-fsyntax-only`.  *Validate:* diag tests.
- [ ] **`-Warray-bounds` on a trailing member array**: `p->a[5]` with `a` the last
  member (`int a[3];`) warns; clang does not (`-fstrict-flex-arrays` default: a trailing
  array may be a flexible one).  *Validate:* diag test, both orders of members.
- [ ] **Designated initializers **: a designator on a
  scalar (`int a = { .x = 1 };`) fails with "expected expression" instead of
  clang's "initialization of non-aggregate type 'int' with a designated
  initializer list"; after a designator error (`{ .a.b = 1 }` on an array)
  vcc stops at "expected '}'" and the column is the member, not the `.`.
  `__atomic_fetch_add` on a `double *` is rejected (clang accepts).
  `vector_size(3)` on `int` says "invalid vector size" (clang: not an
  integral multiple of component size); vector element type errors point at
  the declarator, clang at the attribute.
  *Validate:* diag tests (`test/diag/excess_init.c` style).
- [ ] **Warnings in lazy bodies**: an unused `static` function outside the main
  file is never parsed (`frontend/c/lazy-body.cpp`), so its warnings are missing:
  clang warns `-Wreturn-type` for `static inline int f(void) { }` in a
  non-system header, vcc only with `VCC_EAGER=1`.  A cheap scan of the kept
  tokens, or parsing the body when a warning group it could hit is on and the
  header is not a system one.  *Validate:* a diag test with the function in a
  header; `vtest diag`, `vtest vcc`.
- [ ] **Invalid code accepted**: `void f(static int x)` (clang: invalid storage
  class specifier in function declarator).  From the mutation runs of (`vcc-mutate.py`, since removed; `show missed`): `main` with wrong
  parameter types, an array of an incomplete element type, a call to a
  function with an incomplete return type (clang: "calling 'f' with incomplete
  return type"; a definition is an error now), a K&R definition whose
  parameter count conflicts with an earlier prototype (`void bar(void);` then
  `void bar(x) { }`: clang "conflicting types for 'bar'").
  *Validate:* T4 each, then promote to diag.
- [ ] **Macro notes by spelling**: macro notes are found by spelling in the
  bodies, so a name built by `##` (`CONCATENATE`) is not
  followed and a duplicated token may pick the wrong body occurrence (kernel
  `-pedantic`: 1 031 of 1 536 chains identical to clang's).
  *Validate:* diag tests, the kernel chain comparison.
- [ ] **Merged diagnostics: cases from the D8 branch**: the merge with main kept main's
  implementation where both had one (`frontend/c/flow.c`, `frontend/c/fmt.c`, return-stack-address,
  unused-value/-comparison); the branch's dropped files (`git show ce5d47b:src/frontend/c/`
  `uninit.c`, `format.c`, `unused.c`, `attrcheck.c`) handled these, now marked
  `diag-differs` in `test/diag/*_v2.c`, `portability.c`:
  - -Wsometimes-uninitialized: `if (c && (x = g())) return x; return x;`, an `if` whose
    then-branch only breaks or returns, `if (c) x = 1; else if (d) x = 2;`
    (`uninit_v2.c`), and the edge and the use drawn as numbered path steps;
  - -Wreturn-stack-address: two shapes missed, one extra (`return_stack_v2.c`);
  - -Wunused-value/-Wunused-comparison: four cases (`unused_value_v2.c`);
  - -Wformat for scanf and its family (fmt.c checks printf only).
  *Validate:* `vtest diag`: the `diag-differs` markers go.
- [ ] **Longer fuzz runs** and pp-diff over the whole fuzz corpus.  *Validate:* runs recorded in the plan, findings in
  `regress/`.
- [ ] **PostgreSQL completeness**: TAP tests (`-Dtap_tests=enabled`) not
  run.  *Validate:* the `postgresql` port in `packages/ports` with them on.
- [ ] **What is left of the shared data structures** (`doc/REVIEW-repo-2026-12-25.md`: M1).
  The tree has one hash table, growable array, byte buffer and pair of arenas, and
  `vtest --check` refuses others.  Left: VIR's per-thread arrays, whose pages stay resident after a very
  large function; the C++ front end's `IdentifierTable`, a second one beside the
  preprocessor's.  *Validate:* outputs byte-identical (objects, `-S`), the C++ and Rust
  suites, and CPU and peak memory before and after.
- [ ] **Target-OS code out of the generic files** (restructure 2026-11-09).
  `platform/` has whole files only (Mach-O writer, ELF writer); the
  target-Darwin branches (`DARWIN(c)` and `PP_DARWIN` tests, ~25) are still
  inline in `codegen/` (`unit-emit.cpp`, `data-objects.cpp`, `symbol-name.cpp`,
  `symbol-access.cpp`, `function-output.cpp`, `debug-unit.cpp`, `vir/builder.cpp`,
  `vir/lower-control.cpp`), `arch/a64/codegen/` (`func.cpp`, `abi.cpp`),
  `arch/a64/vir/` (calls, function, instructions, returns-and-jumps),
  `include/frontend/c/cc.h`, `include/frontend/pp/pp.h`.  Give them hooks in `platform/<os>/`
  once the x86-64 backend shows which differences are per OS and which per
  CPU (Apple arm64's ABI is both).  *Validate:* outputs byte-identical,
  `vtest abi`.
- [ ] C++ with `-g -O0`: a named return object built in the caller's
  storage has no location (CodeRabbit on #1147); validate with
  `vtest debug-values` on an NRVO local.
- [ ] C++ with `-g -O0`: locals of a statement expression in a
  variable length array's bound are not described (CodeRabbit on #1147);
  validate with `vtest debug-values`.
- [ ] vas: EVEX byte and word rows (`vpsubb`, `vpaddusb`, ...) accept an embedded broadcast `{1toN}` that clang rejects (CodeRabbit on #1163); validate with a `vtest vas-obj` case of the rejected forms (`vas-enc.py` is gone).
- [ ] C++: wide-vector aggregates passed through `...` go in ymm registers, clang passes them on the stack; unsigned 64-bit conversion from x87 sets a spurious invalid (CodeRabbit on #1163).

### Code of Skia against clang (measured 2026-12-25: instructions 1.059 at `-O1`, 1.128 at `-O2`)

- [ ] **`__builtin_convertvector` from 64-bit lanes to floats is a lane at a time** on AVX2: Skia's `load_16161616` is
  646 instructions, clang's 31, which knows that `px & 0xffff` fits a dword.  The bits are known only behind the
  inliner, so it is a rule on VIR.  Validated by an `asm-shape` test of `cast(px & 0xffff)`.
- [ ] **`_mm_min_epu32` and its like (`__builtin_elementwise_min`, `_max` of integers) in Skia's `div_uint`** are a
  lane at a time: 224 instructions, clang's 19.  Validated by an `asm-shape` test of each width.
- [ ] **Spills of vectors**: `lowp::evenly_spaced_gradient` spills 11 on its short way, clang 8.
- [ ] **thread-branches moves no way that ends in a switch, an invoke or an asm goto**
  (`vir/thread-branches/keep-todo-way-is-a-switch`).
- [ ] **The search for a loop to peel is quadratic** (`vir/pass/unroll-branches.cpp`): it asks `loop_contents`, which reads
  every block of the function, before the cheap `loop_peels`; with 2,000 loops that is 34 of 53 G instructions.
  `delete_loops_run` likewise.  Validated by the time of a function with 1,000 and with 2,000 loops.

## Inline asm limits (found by vtest asm-random, 2026-12-15)

Refused with an error, not miscompiled; clang and gcc compile them.  The generator stays inside them
(`src/bin/vtest/asm-shapes.cpp`).

- [ ] **x86-64: an asm with 12 register operands.**  "out of general registers": 11 are given out.
- [ ] **x86-64: a vector register output of `asm goto`.**  (`lower-asm.cpp`, `function.cpp` of the C++ builder.)
- [ ] **A register output of `asm goto` takes two registers**, its own and its slot's address, so half as many fit.
  *Validate:* raise the generator's limits and run the suite.
- [ ] **x86-64: a symbol plus an addend of 2^53 or more as a stack argument** is "function too large":
  `x64_vir_addend_add` (`arch/x64/vir/moves.cpp`) adds it 2^31 at a time when it has no second register.
  *Validate:* `f(1, 2, 3, 4, 5, 6, (unsigned long)&x + 0x4000000000000000UL)` compiles and runs.

- [ ] **x86-64: the `Yk` constraint** (a mask register other than `k0`).
- [ ] **`-falign-functions=N` has no effect** (`driver/cmdline.cpp`): functions stay aligned to 16.
  *Validate:* the `.p2align` before a function in `vtest asm-shape`.

## g++ as the host compiler and as the reference for headers (2026-12-14)

- [ ] **vcc built by g++ and by clang emit different code for the same input.**  `v++` built by g++ 15
  (`build/gcc`, `cmake -DCMAKE_CXX_COMPILER=g++`) matches clang's build on `src/test/vcc`, `cxx/run` and
  `cxx/sema` at -O1 except `atomic_nand_minmax.c`, `vec_float_lanes*.c`, `vec_wide_lanes.c` and
  `isfpclass.cpp`: instruction or register order only.  Probably an unspecified evaluation order
  (`f(a(), b())`) or an iteration order somewhere.  Validated by: the objects of both builds are
  byte-identical on those files.
- [ ] **gcc's x86 intrinsic headers in C.**  The C++ front end compiles `<immintrin.h>` from gcc's include
  directory (SSE to AVX2 programs run as g++'s do); the C front end does not know gcc's `__builtin_ia32_*`
  builtins (`__builtin_ia32_vec_init_v2si`, `__builtin_ia32_punpck*`, `__builtin_ia32_rdseed_*`, `__builtin_ia32_xbegin`,
  `__builtin_ia32_directstoreu_*`) or the `__m64` vector conversions of `<mmintrin.h>`.  Validated by:
  `v++ -x c -fsyntax-only -nostdinc -isystem /usr/lib/gcc/x86_64-linux-gnu/15/include ...` on `<immintrin.h>`.
- [ ] **Edge cases CodeRabbit found on #1392.**  (1) `struct C { using T = char; void f(int (*p)() noexcept(sizeof(T) == 1), int T); };`:
  the noexcept operand is analysed with the later parameter `T` visible (a type name used as an expression; clang
  accepts, a namespace-scope function does too): the parameter scope's visibility in a complete-class context
  (`sema/exception/noexcept-specifier.cpp`).  (2) `typedef int I __attribute__((aligned(1)))`: accepted for
  arithmetic types (gcc's `__x86_float_u`) but `alignof(I)` stays 4, as for vector typedefs.  (3)
  `constexpr double d = (double)1.0Q;` is refused: `evaluated_type()` leaves out `Float128`.  (4) A trailing
  `aligned`/`packed` on a class template is refused (`sole_decl_specifier`): applying it needs the declaration's
  attributes at instantiation.  Validated by: each snippet against clang.

## C++ on x86-64 (found porting cxx-run to vtest, 2026-12-14)

- [ ] **x86-64 layout of `_BitInt(N)` and ext_vector_type in the C++ front end.**  Both follow AArch64
  whatever the target: `alignof(_BitInt(128))` is 16 (x86-64: 8) and `alignof` of a 512-bit
  `ext_vector_type` is 16 (x86-64: 64).  `bit-int-type` and `ext-vector-type-alias` in
  `src/test/cxx/run` assert AArch64's layout (`cxx-run-requires: cpu=aarch64`: not collected on x86-64).
  Validated by: the same asserts with x86-64's values (clang's), compiled on x86-64 without the requirement.
- [ ] **-g: every name is written out in `.debug_info`.**  A class's name with its template arguments
  (`DW_FORM_string`) is there once per place that says it; clang's are in `.debug_str`, once.  Our `.debug_info` for
  libc++'s gdb test is 823 KB, clang's 339 KB.  Nested classes are entries of their namespace ("A::B"), not of their
  class, and a member function's declaration has no template arguments.  Validated by: `debug-values`, and that size.
- [ ] **-O1 debug info: a loop counter that `induction-offsets` strength-reduces has no value.**  The pass
  (`vir/pass/induction-offsets.cpp`) replaces `i` by the byte offset `i * 4`; debug info has no expression
  that says `offset / 4`, so gdb prints `<optimized out>` for `i` at -O1 (and -O2 when the pass fires).
  `src/test/debug-info/optimized-counter.c` runs at -O2 only for this.  Validated by: it at -O1 too.

## vlink, PE: a section aligned past the image's section alignment (2026-12-24)
An object whose section asks for 8192 bytes (`alignas(1 << 13) int x = 7;`,
x86_64-pc-windows-msvc) is linked at the default section alignment of 4096
without a word: `&x % 8192` is 4096 at run time.  link.exe is documented to
refuse it (LNK1164) unless /ALIGN is as large; vlink is to refuse it too.
Validate: `vtest vlink-msvc-cmdline`, a case with such an object.

## Found writing sema2's debug information (2026-12-25)

- [ ] **A slot nothing uses keeps its place in the frame.**  `struct D { int f(); }; inline int D::f() { return 3; }
  int main() { return D{}.f(); }` at `-O2` has `subq $24, %rsp`: `virbuild_pass_slots_drop_unused` runs only when
  promotion changed the function.  *Validate:* `asm-shape`, no frame in `main`.
- [ ] **What `-g` still says wrongly or not at all** (review of PR 1645; most of it before sema2 too).  Structured
  bindings are not described (`auto [x, y] = p;`: clang gives `x` and `y`).  A member function's reference parameter is
  shown as a pointer, so gdb cannot call it.  An unsigned enumerator above `INT64_MAX` is negative.  A static inline
  member nothing uses, `this` in an implicit constructor and the size of a variable-length array are missing.
  `_BitInt(100)` has no type.  *Validate:* `debug-values/classes.cpp`, each printed as from clang's program.

## C++ parser: unparsed declarations scanned per name (2026-12-11, CodeRabbit on #1293)
`Parser::unparsed_may_declare` walks the whole syntax tree for each
undeclared-for-certain question while one `Unparsed` node exists (up to
32), so a TU with one early unparsed declaration and many later lookups is
quadratic.  Keep the `Unparsed` nodes' indices as they are made and scan
only those.  Validated: a generated TU (one unparsed declaration, 10 000
template functions calling an undeclared name) parses in linear time;
its instructions (`perf stat`) no worse on a file without one.

## vir::emit's checks (2026-12-11, CodeRabbit on #1274, code of #1267)

`include/vir/build.h`: `emit` with `char` or `bool` flags does not compile
(`std::in_range`); an immediate over 32 bits is cut, not refused; a result type
out of range is shifted by before it is rejected; `Icmp`/`Fcmp` accept operands
of two types until the verifier.  `SPEC-vir.md` 7.5.1a says `i16x8` is for the
listed operations "only", which 7.5.1c and the opcode table contradict.

## arm64 under vtest (found running the C suites for aarch64, 2026-12-14; `when=arch:aarch64` in the tests)

- [ ] **A64-vlink-more**: vlink's arm64 glibc executables lack TLS against symbols of shared objects (an error), `-static-pie`, BTI/PAC PLT entries.  All arm64 results were taken under qemu-aarch64, not on arm64 hardware.  Validated by: `vtest vlink-dyn`
  without `NAME.aarch64.` / static exclusions on an x86-64 host, and the arm64 CI job's runs.
- [ ] **A64-sync-16**: a 16-byte `__sync_*` calls libatomic's generic `__atomic_compare_exchange` on arm64, so it does not link without `-latomic`; clang expands it (gcc-dg/pr114310, xfail).
- [ ] **A64-bitint-long-double**: `_BitInt` <-> `long double` (binary128) conversions fail at every width (bitint float/*-long_double, xfail).
- [ ] **A64-tcc-95-bitfields**: tcc-tests2/95_bitfields prints different layout lines on arm64 than the x86-64 expectation; needs an arm64 expectation checked against clang.

## Constant evaluation left after long double (2026-12-18)
- **A constant variable as the control of an SSE4.2 string compare**:
  `constexpr int c = 0x0c; __builtin_ia32_pcmpistri128(a, b, c)` is refused
  ("a control that is not a constant"; `small_constant` knows literals and
  their arithmetic, not a read of a constant variable); clang accepts.  Check:
  that call at `-O0` with `-msse4.2`.
- **`(__int128)` of a long double** (`(__int128)-0x1p127L`) is not folded yet
  (`softfloat.h`'s negation of the minimum no longer overflows).
- **Wide long double variables with static storage duration**: file-scope
  `constexpr` ones and objects of them are read by later constant expressions
  (`cxx/run/constexpr-long-double-wide-arith.cpp`); still open are static locals
  and a `constinit` one, which CodeRabbit's review of #1453 asked to check (the
  value lives in `wide_variables`, read by the evaluator and emitted as data).
- **NaN payloads of a wide long double**, converted to or from it, answer unknown.
- **`_Complex long double` arithmetic and conversions**: passing, returning
  (st(0) and st(1) on x86-64, q0 and q1 on arm64), the parts, the conjugate and
  the library's `c*l` functions work (`complex-long-double-abi`); `+ - * /` on
  two of them and a conversion to or from another complex type are refused.
  Check: `_Complex long double a = b + c;` compiles as clang's.
- **`__builtin_cpu_init` on arm64** is accepted by C++ and refused by C (LLVM 19
  has it on AArch64).
- **`__float128`**: `evaluated_type` leaves out `Float128`, so `1.0q / 3 < 0.34q` and
  `__builtin_fabsf128` are refused where clang folds them; the long double code
  (`Kind::LongDouble`, binary128 bits) is the model.
- **Scalar `__builtin_elementwise_*`**: `abs`, `fma`, `min`/`max` of integers,
  `add_sat`, `popcount` are not evaluated on scalars (clang folds them).
- C++23 immediate-escalating functions (P2564), C++26 placement new and labeled
  `break`/`continue` in constant evaluation: `clang-failures.txt`'s
  `cxx2b-consteval-propagate`, `cxx2c-constexpr-placement-new`,
  `labeled-break-continue-constexpr`.

## From CodeRabbit on the combined exceptions PR (#1383)
- C++ constant evaluation: `locate_element_array` gives a recovered array
  pointer extents but no string-literal identity, so `&"x"[0] == &"x"[0]` of two
  tokens folds to false (clang: not constant); and an array-element pointer
  against a member pointer of the same object (`&a[0]` vs `&a[0].i`) falls to
  Unknown.  Validate: a `cxx/run` program, clang on both.
- C++ emitter: asm fixed registers over comma alternatives (`"+a,b"` with an
  rbx clobber) choose the last alternative's register; try the alternatives in
  order.  Validate: `vtest vir-x86`.
- x86 `__builtin_ia32_lfence` and `__builtin_ia32_sfence` lower to one full VIR
  fence (a
  stronger barrier, so correct); distinct instructions need VIR fence kinds.
  Validate: assembly check in `vtest vir-x86`.
- `__builtin_object_size`: a nested array's flexibility is decided by its own
  declaration, not the enclosing layout (`flexible_member`).  Validate:
  `vtest cxx-run -k object-size`.
- Windows x64 (MSVC): the registers of small vectors of floating lanes, results
  and arguments apart, against clang for `x86_64-pc-windows-msvc`.
- MSVC run harness: a separate test should exit a worker thread to check
  thread-exit destruction.  Validate: the runner's msvc job.
## macOS, what is left (arm64-apple-macos)
- [ ] **T-darwin-debugger -g is checked by reading it, not by running a
  debugger**: `dwarfdump --verify`, and lldb's line breakpoints, types and
  static variables without a process.  Validate: `vtest debug-values`' stops
  and values from lldb, on a Mac with Developer Mode on.
- [ ] **T-darwin-link-relocatable `vlink -r` is an error for Mach-O.**
  Validate: `vtest rust-depfile` with `-r`.
- [ ] **T-darwin-dead-strip vlink accepts `-dead_strip` and removes nothing**
  for Mach-O; a weak definition that another object's replaces stays in the
  image too.  Validate: the size of `v++` against ld64's.
- [ ] **T-darwin-ifunc `ifunc` is an error on Mach-O** (clang makes a
  `.symbol_resolver`).  Validate: `inline/gcc.dg-ipa-ipa-pta-19` loses its skip.
- [ ] **T-darwin-cfstring `__builtin___CFStringMakeConstantString`** (`CFSTR`)
  is not implemented.  Validate: a CoreFoundation program that prints one.
- [ ] **T-darwin-simd `<simd/simd.h>` in C** fails at `simd/vector_make.h`
  ("expression is not assignable").  Validate: the header alone, `-fsyntax-only`.
- [ ] **T-darwin-vtest-program `--program` and the machine state of a fault** are
  the ELF loader's (`bin/vtest/vtest.cpp`), not `macho-run.cpp`'s.  Validate:
  the three cases `s1-acceptance` drops on macOS.
- [ ] **T-self-stack The C++ front end's frames are larger when vcc compiled it**:
  1.65 times clang's over sema2's functions, 2.1 before the slots of inlined copies
  shared their places.  `cxx-run/instantiation-depth-1000` passes with the self-built
  v++ on Linux since (CI's `x86.self-host`; 14.7 of the 16 MB it may take, clang's
  v++ 7.4); on macOS, where it was refused, not run since.
  Validate: that test with the self-hosted `vtest` on macOS.

## cold-blocks reads predecessor lists that may not be there (2026-12-27)

- [ ] **[P] `vir/pass/cold-blocks.cpp`: a block that only cold blocks reach is mostly not marked `cold`.**  `reached_from_cold`
  reads `predecessor_count` and the dominators, and the pass calls neither `cfg_build` nor `dominators_build`: after a pass
  that changed the function the lists are gone and the count is 0, so the rule does nothing.  With the lists there,
  `cxx/run/virtual-dataless-bases` at `-O1` for arm64 marks nine blocks cold, not four.  The fix changes the
  layout of 51 of the 4,541 programs of `cxx/run` and `test/vcc` that compile there.  Validate: a `vir-shape` test of a landing pad's
  successor marked `cold`; then canon can keep the lists (PLAN-vir-incremental-canon.md, IC1).

## Volatile copies (review of #1701, 2026-12-26)

- A volatile record past 256 bytes is copied by `rep movsb` on x86-64, a byte at a time to a device; clang and gcc
  use wider accesses.  Validate: `volatile` in `src/test/asm-shape/volatile-record-large.c`.
- **[P]** `_Float16` complex products: clang and GCC compute the products and the sum in `float` and round once, vcc
  rounds each operation, with `-ffp-contract=off` too (`-march=x86-64-v3`).  Validate: the products of random
  `_Complex _Float16` equal clang's.
- `(*s)++` on a volatile `_Complex` stores only the real part, the one it changes; clang stores both.  Validate:
  `src/test/volatile/wide-values.c`.
- `return ++s->f` on a volatile `_Bool` bit-field reads its unit twice before the store, as clang 23 does at `-O0` to
  `-O2`; gcc reads it once.  Validate: `src/test/volatile/access.c`.

## Intel syntax in the assembler (review of #1707, 2026-12-26)

- Expressions have the precedence of AT&T's operators: `and ecx, 1&2+3` gives 3, `llvm-mc` gives 1, and
  `[rbp + 1 + 1<<1]` adds 2 for 4.  Intel's `+` binds tighter than `<<` and `&`.  Validate: `vas-obj/x86-intel-operands.s`.

## MSVC target, from CodeRabbit on PR 1391 (2026-12-15)
- `__vectorcall` is parsed and dropped (frontend/c/attribute.cpp): the function keeps the default convention, so it does
  not interoperate with cl or clang (decorated name `f@@48`, xmm0-xmm5 for six floats).  Needs the convention in the
  function type, argument lowering and the symbol name.  *Validate:* a vcc test calling a `__vectorcall` function of
  six float parameters against clang's object.
- Drive-relative output paths (`C:out.s`) count as absolute in `path_is_absolute` (driver/job.cpp, diag/report.cpp:181):
  with batch `-C` they are written under the process's directory on that drive, not the job's.  *Validate:* a batch
  job with `-C C:\project -S -o C:out.s`.
- `__va_start(p, n)` with a `char **` variable instead of `&ap` fails in the walker (frontend/c/builtins-call.cpp:
  the `vM.` signature converts `p` to `char *` and its address is asked for).  *Validate:* the CodeRabbit example
  compiles and initializes `ap`, as clang does.
- vtest's failure history and `-x` (CodeRabbit on PR 1391, minor): `--failed -x -j1` leaves the second failure unjudged but
  records it as a pass (bin/vtest/check.cpp); an ordinary `-k A` run empties `failed_names` before the history update
  (collect.cpp); `-x` limits the report only in `judge_item`, so the forked backends print every failure (suite.cpp);
  snapshot suites (`vtest diag`) never record failure history (suite.cpp, `snapshot_run`).  *Validate:* a
  vtest-self case per item.
- A vcc test of the MSVC `long double` call ABI (codegen/vir/lower-call.cpp): the argument and return of a `long double`
  as a double on `x86_64-pc-windows-msvc`.  The existing long-double-test.c is built by the host compiler; the new one
  must be compiled for the Microsoft target and fail without the change.

- C++ mangling of an expression in a signature (found on harfbuzz): a
  dependent member in it (`decltype(sizeof(int[is<T>::value + 1]))`) is
  refused, and `T` named inside `sizeof` there is not recorded as a
  substitution candidate (`ET_` where clang writes `ES0_`).  Validate with a
  run test whose symbols match clang's.
- C++ overload resolution (found on harfbuzz's `hb_array_t<T>`): a class with
  `operator arr<const T>()` and a `template <class U> operator U *()` compares
  with no pointer (`[expr.type]`: the built-in candidates take no types from
  conversion function templates there).  And where a sibling specialization's
  constructor template competes with a non-explicit conversion function
  (`arr<const T> c = m;`, or `m` as an argument), vcc calls the constructor
  where clang calls the function: a miscompile.
- C++ mangling: `names_dependent_parameter` maps a parameter by its written
  position, wrong where an enclosing class pack expands to other than one
  parameter before it (CodeRabbit on #1416).
- C++ covariant returns in constant evaluation: the return path is found by
  scanning the class's primary table, which may pick the wrong one of a
  repeated base (CodeRabbit on #1416).

## The C preprocessor under the C++ front end (review of #1442)

Each is validated by a test in `src/test/diag` or `src/test/pp` against clang.

- vbuild's in-process prefix still uses the C++ front end's preprocessor: the C
  one needs state threads can share; then delete the old one.
- `1e+R"(??=)"`: the trigraph scan must take a whole pp-number.
- A literal's suffix that names a macro (`"a"_x`) is expanded first.
- Line splices between the parts of `.*`, `->*`, `<=>`, `<::` and a suffix.
- `.*=`, `->*=`, `<=>=`: the joining takes only the next C token.
- The spelling location of a token from a header included twice.
- `-fno-dollars-in-identifiers` is not passed to the C preprocessor.
- `module`/`import` marks after a macro of that name, or an empty macro.
- `x ## __VA_OPT__(.) ## y` with an empty `x` keeps a space (also on main).
- A test that an assembler error quotes no source line.
- `#pragma/**/push_macro` and a spliced `pragma` keyword are not recognized.
- C++ front end: "constexpr function never produces a constant expression" for a body that bit_casts an uninitialized object (`int v; return __builtin_bit_cast(unsigned, v);`, clang's -Winvalid-constexpr): the potential-constant evaluation reads the object as unknown.  Validated by `SemaCXX/constexpr-vectors-access-elements.cpp:69` leaving clang-accepted.txt.

## Constructor templates, overriding and lookup (reviews of #1581, #1591 and #1592)

Each is validated by a test in `src/test/cxx/run` or `src/test/diag` against clang.

- `new E[2]{}` with an element whose default constructor is explicit is accepted (clang refuses it).
- `A{.i = 1, .e{}}` with an explicit constructor of `e` is refused.
- `IL x{}` calls the list constructor when the default one is a template.
- sema2: `template` is demanded in `(&static_cast<K &>(x))->only<int>()` and
  `static_cast<K &>(x).K::only<int>()`, K a class of no template.
- sema2: `override` in an instantiated class template's member that overrides nothing is accepted.
- sema2: `union M { X x; int y = 0; };` with X's constructor private counts as constructible.
- sema2: a deleted implicit move assignment that overrides is accepted, and a base's `operator=`
  with a ref-qualifier is not checked against the implicit one.
- sema2: statements the parser kept as tokens: `vm<L<int>>=8;` is refused with "vcc does not analyse
  statements the parser kept as tokens yet" and a class member `L<L<int>>=3;` with "no node"; clang asks for
  a space between the `>`.  *Validate:* a diag test with clang's message.
- sema2, ranking: for a `C *` argument `f(A *const &)` loses to `f(const A *&&)` (clang and gcc: the first,
  [over.ics.rank]/3.2.5 before /3.2.3), and `f(const C *)` against `f(const C *const &)` is not ambiguous.
- sema2: `template <class T> struct M { template <auto> struct Q; template <T N> struct Q<N>; };` is refused
  as not more specialized than the primary template.
- sema2, wrong function without a message: in a generic lambda a block's function declared after
  the call is found (`int k(long); auto l = [](auto x) { return k(x); }; int k(int);`), and a
  using-directive written after a call is seen by it.
- sema2: valid pack expansions refused with "unexpanded parameter pack": `requires(Of<T>... x)`,
  `val<void (*)(Of<T>...)>()`, `g(Of<T>{}...)`, `__type_pack_element<0, Of<T>...>`.

## Immediate functions in sema2 (review of #1593)

- Nested immediate invocations: `ap(give())`, where give() returns an immediate function's address.
- Pointers to consteval members are "not analysed yet".
- A captureless lambda whose call operator is immediate, converted to a pointer, is accepted by
  `-fsyntax-only`.
- C++23: `static constexpr int v = cap(one);` in a class template is accepted, and so is
  `constexpr int i = f();` with `int f(P p = one)`; clang 23 refuses both, [expr.const] does not.
- `ConstantExpressionRules::immediate_subobject()` walks a class's subobjects at each default
  construction; an answer kept per class would do.

## C++ front end: gaps found bringing up WebKit (#1587, 2026-12-24)

Each is accepted by clang unless it says otherwise, and is validated by a test
in `src/test/cxx/run` (or the suite named) that compiles and passes.

- An abbreviated member template with a trailing requires-clause defined
  outside its class: `int F::call(auto x) requires(...) {}`.
- A default argument that calls a consteval function with a source location:
  `consteval int line(int l = __builtin_LINE())`.
- `__builtin_LINE()` in a default argument that a nested `{}` uses is the line of what the outer list initializes:
  `new In{` with the `{}` on the next line; clang gives the inner list's line.
- `[] __attribute__((aligned(64))) {}`: `aligned` on a lambda.
- `f(TL<T, U>)` against `f(TL<T, typename Id<T>::type>)` is ambiguous; clang takes the second.
- A private name in a requires-clause hides the same error in the body.
- `template <class U, A::H *P> friend struct Z;`, with `A::H` private and `A` the class befriending `Z`.
- A generic lambda captures `this` for a non-dependent call it need not, and
  not for a qualified name `S::s1(v)`.
- `struct { int x; k{(int)c...} }`: a scalar's braced list with a pack.
- `__builtin_reduce_max` and `_min` on float vectors; reading a lane of a
  `_Float16` vector; a `long long` vector times a runtime scalar.
- `[x = 1] noexcept(... x ...) {}`: an init-capture named in the
  noexcept-specifier.
- A constrained friend loses its requires-clause.
- `int f(auto x);` defined as `int f(auto &&x)` is accepted until it is used;
  so is an out-of-class definition whose trailing requires-clause differs.
- noescape as a part of function types; GNU `__attribute__((noescape))`.
- `__attribute__((suppress))` before a statement; `vector_size` on a qualified
  name is refused.
- Unions with a 32-byte vector, and a struct of one with an empty
  `[[no_unique_address]]` member, are passed unlike clang under `-mavx2`
  (`src/test/abi`, `src/test/cxx/abi`).
- C: `struct { V8 a; int : 5; }` and a union of a 16-byte vector with a leading
  unnamed bit-field are passed unlike clang (`src/test/abi`).
- An alias template given a pack expansion before arguments of its own:
  `A<P..., char>` of `template <class X, class... T> using A`.
- 16-byte atomics: an implicit read or an assignment of an `_Atomic` object
  (refused; the builtins that move one call libatomic, those that compute on
  an `__int128` are refused).
- `[&j] { up(j); }`, a lambda without `this` in a non-static member function
  that calls a static overload of a set with non-static ones.
- `Z::V` of an opaque alias's member type in a cast or a local declaration is
  kept as tokens.
- `T *t[1]` with `T` an unexpanded pack in a data member is accepted; clang
  rejects it ([temp.variadic]/7).
- `std::views::common` over `take_while` with libstdc++ 15: a noexcept operand
  at `bits/stl_iterator.h:2212` is refused.
- `decltype(o)::I{}`: a braced functional cast after a decltype's
  nested-name-specifier is kept as tokens ([expr.type.conv]).
- Accepted, clang refuses: a private using-declaration's name used from a class
  derived from that one without the base's name: `g()`, `D::f(1)`, `D::v`,
  `this->pf(1)` ([class.access.base]/5).
- Accepted, clang refuses: a temporary bound to a reference member of a member
  aggregate by a mem-initializer, `C() : a{5}` with `struct A { const int &r; }`
  ([class.base.init]/8; not `a{A{1}}`, which clang accepts).
- Accepted, clang and gcc refuse: a capture-default in a lambda of a template's
  requires-clause, concept, variable template initializer or trailing return
  type at namespace scope ([expr.prim.lambda.capture]/3; clang accepts it in
  a class member's).  Validated by `SemaCXX/lambda-unevaluated.cpp:230`
  leaving clang-accepted.txt.
- Accepted, clang refuses: `return "a"` in a function whose trailing return
  type is a lambda's call, `decltype([&] { return value; }())`, instantiated
  as double.  Validated by `SemaCXX/lambda-unevaluated.cpp:259` leaving
  clang-accepted.txt.
- Refused, clang accepts: `d.B::f(1)` where the class of `d` itself has a
  private `using B::f` ([class.access.base]/5: named in B, it is public).
- An element of an array temporary, `I3{1, 2, 3}[0]`, is refused by code
  generation ("initializer_list").
- `A b{}` with a defaulted default constructor and an initializer_list one calls
  the latter ([dcl.init.list]/3.5), silently.
- A static inline data member of an explicit specialization that nothing names
  is not initialized.
- `B p({1}, 2)` of an aggregate: a braced list in a parenthesized
  expression-list is refused.
- `std::vector v{1, 2, 3}` with libstdc++ is refused.
- `__PRETTY_FUNCTION__`: an enumerator prints as its number; `&id`, `nullptr`,
  vector types, member function pointer types and operator new differ from
  clang's.
- With `-mavx` a union of a `__m256` and an array or a scalar is returned in
  memory, by clang in ymm0 (`src/test/abi`).
- `-latomic` is needed where clang inlines 16-byte atomics: `-mcx16`, arm64.
- The x86-64 assembler encodes AVX instructions whose register operands differ
  in size (`vaddpd %xmm1, %xmm2, %ymm3`, `vmovddup %xmm1, %ymm2`) instead of
  refusing them (`src/test/vas-obj`).

## WebAssembly (2026-12-27)

- `_Noreturn` on what is no function (`int _Noreturn n;`, a data member, a parameter, a typedef) is accepted in C++; clang:
  "'_Noreturn' can only appear on functions".  Validated by a case of `vtest diag`.
- Debug information has a function's locals at `-O0` only, all in the function's scope; from `-O1` on a local has no location, as
  WebAssembly's locals are not described (`DW_OP_WASM_location` in a location list).  Validated by `vtest debug-info`.
- `vlink --no-gc-sections` drops the functions of a duplicate COMDAT, which wasm-ld keeps in the module.  Validated by a
  case of `vlink-wasm`.
- `vlink --build-id` is accepted and writes no `build_id` section; wasm-ld writes one.  Validated by a case of `vlink-wasm`.
- An unknown `-m` option (`-mfoo`) is accepted silently, on arm64 too; clang: "unknown argument".  Validated by
  `driver-command-lines`.

## Rust in CI (2026-12-27)

- What needs the library of 1.97 does not run in CI, which does not fetch it: unwinding (`unwind`, `coroutine-unwinds`,
  `clone-unwinds`), the coroutines of `coroutine-frames` and `rust-macros` (`src/tests.cmake` registers them where
  `work/rust-src/rust-src-1.97.0` exists).  Frames without the library are `coroutine-jumps` and `src/test/vir/coroutine`.
  *Validate:* the image of `.github/ci/Dockerfile` has the library, and `rust-run` takes it.
- `become` with arguments in memory, or on the stack, is refused but for x86-64 System V (`src/test/rust/run/tail-calls.rs`).

- On a Windows host no program of procedural macros is started (`port::process_start_connected` of
  `src/include/host-windows/host/process.h` always fails), so `rust-depfile` drops `no-macros` and `broken-list` there.
  *Validate:* the two cases in `src/bin/vtest/suite-rust.cpp` without their `#ifdef`.

## Left of sections on the first C++ analysis (2026-12-25)

- `cmake --workflow --preset macos`'s `vlink-macho` step passes the candidate build as
  `--base`, so it checks that the 80 programs link and run, not that vld's
  output equals a reference's: build a base from the merge-base there once the macOS job's
  checkout has history (`vbench.py mkbase` is gone).
- C++ mangling of `pass_object_size` parameters: clang appends `U17pass_object_sizeN` to the parameter type (`_Z7size_ofPvU17pass_object_size0`); vcc mangles `_Z7size_ofPv` (found with src/test/cxx/sema pass-object-size.cpp; the function is flagged `GnuFlag::PassObjectSize`, per-parameter info is not kept). Validate with vtest cxx-mangle-unit.

## C++: names in a template argument of an unevaluated operand (2026-12-27, Boost)
`sizeof(I<&f<int>>)` with `template <void (*)()> struct I` and an `f` with the attribute `used` defines and emits `f<int>` in clang and GCC:
the template-argument is a constant expression of its own ([expr.context]/1), not part of the unevaluated operand.  sema2 leaves it undefined,
and `requires (&f<T> != nullptr)` defines one that clang does not.  Validated by: a `cxx-run` test whose `.symbols` are clang's.

## vnm, vobjcopy, vlink -r: objects of more than 65279 sections (2026-12-27, Boost)
`v++` writes them (SHN_XINDEX, SHT_SYMTAB_SHNDX) and `vlink` links them; these three refuse them with a message.  Validated by: `vnm` of
`cxx/run/object-of-many-sections.cpp`'s object prints what `nm` does, and `vobjcopy`'s and `vlink -r`'s output links and runs.

## C++: a member template only a partial specialization has (2026-12-27, review of #1749)
With `template <class T> struct R { static constexpr int value = 3; }; template <class T> struct R<T *> { template <int I> static constexpr int
value = I; };`, `K<R<int *>::value<7>>` is a syntax error: the parser finds an explicit specialization by its arguments, but matches none with a
partial one's and takes the primary's `value`.  Validated by: that line in `cxx/run/temp.names-member-template-of-specialization.cpp`.
