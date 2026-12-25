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
- [ ] **R24-17 [P] `vtest sema2-run -O 0` fails 25 of 3,759** (symbols differ from clang's), and neither
  `sema2-run` nor `sema2-claims` is in CI.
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
  is refused, as the `alias` attribute is in both analyses.
- [ ] **R24-106 [P] C++: `#pragma redefine_extname foo bar` is used up by an overload**: with `int foo(double)` declared
  before `extern "C" int foo(int)`, both analyses warn for the first and leave the second named `foo`; clang names it `bar`.
- [ ] **R24-107 [R] x86-64: the address spaces 256 to 258 (`__seg_gs`, `__seg_fs`, `%ss`) and 270 to 272 are refused** in C, and
  the attribute in C++.  They were dropped in C, so an access went without its segment.  A Linux x86-64 kernel needs them.
- [ ] **R24-103 [P] C++: names still exported under `#pragma GCC visibility push(hidden)`** that clang hides.  Both analyses:
  a class first named by a friend declaration inside the region (`struct H { friend struct FS; };`, `FS` defined after it);
  a specialization outside it whose argument is hidden, `&hidden_var` or a class template (`tv<&hidden_var>()`,
  `tt<HT>()`).  `-fsema2` also: a function first declared by a friend declaration, and a class first named in a parameter
  (`void par(struct PS *);`).  Both also: a specialization with a hidden type in a function type (`f<void(H)>()`) or a
  pack (`g<int, H>()`).  *Validate:* `cxx/run` symbols, `pragma-visibility-weak-extname.cpp`.
- [ ] **R24-104 [P] `-O1 -g`: a value the debugger could have is optimized out**: in `long v = *(unsigned char *)p; int w = v;`
  `v` is shown as `<optimized out>` and `w` is right.  The load now has `w`'s type, and a register would hold `v` too, but
  a 4-byte spill slot would not.  *Validate:* `debug-info`.
- [ ] **R24-35 C++ headers of libstdc++ 15 that fail**: `<iostream>` and 8 others at `-std=c++98`, `<ranges>` and 5
  others at `-std=c++26` (with `-fsema2` also at C++23).  The default analysis cannot generate code for `std::println`;
  `-fsema2` can.
- [ ] **R24-36 [P] MSVC target: a name the mangler refuses becomes its Itanium name** (templates, special members, vtables,
  RTTI) instead of an error, so it cannot link with cl's objects.  `[[msvc::no_unique_address]]` has no effect.
- [ ] **R24-44 [P] vlink x86-64: wrong programs with exit status 0.**  A reference
  into a discarded COMDAT group becomes address 0 (arm64 has the check); TPOFF32, DTPOFF32 and 8- and 16-bit relocations
  have no overflow check, and GOTPCRELX is relaxed when the target is over 2 GB away (`arch/x64/ld/relocation.cpp`); a
  mergeable section with relocations loses them (`ld/input-sections.cpp`).
- [ ] **R24-46 [P] Objects with very many sections**: from 65,280 sections the ELF writer's count wraps and the object is
  wrong, exit status 0 (`platform/linux/elf.cpp`); the PE linker refuses our own objects above 32,767.  Group headers (ELF)
  and COMDAT lookup (PE) are quadratic: 40,000 groups take 1.78 s, clang 0.14 s.
- [ ] **R24-47 [P] Mach-O writer**: a branch to a weak symbol in the same section is patched without a relocation, so a strong
  definition elsewhere is ignored; absolute symbols are dropped (`platform/darwin/macho.cpp`).
- [ ] **R24-48 vbuild: a command that fails after writing its output counts as done in the next build**
  (`bin/vbuild/build.cpp`); ninja runs it again.  vbuild has no registered test.
- [ ] **R24-51 port/**: `fault.cpp` replaces `reserve.cpp`'s SIGSEGV handler without calling it (`vtest --record`), so a crash can
  be reported where there is none; `task.cpp` waits forever if no thread can be created; found by reading.
- [ ] **R24-52 [P] Casts to a reference that the default analysis still refuses** and clang accepts: to a known bound from an
  array of unknown bound (`extern const int u[]; (const int (&)[5])u`), `(int (&&)[5])c5` of a const array,
  `(const int *&&)ip`, and `(const int (&)[5])cv5` of a const volatile array.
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
- [ ] **R24-102 [R] sema2: a chain of 20,000 `__int128` operators is refused** ("nested deeper than the stack allows"); the
  first analysis compiles it.  Each operation makes a temporary object (`Lowering::continues_chain`).
- [ ] **R24-108 [R] C++: a template sees private members that only its user may name**, in both analyses.  With
  `template <class T, class = void> struct Sees { static constexpr int v = 0; };`, a partial specialization for
  `decltype(void(T::hidden))` with `v = 1`, and `C::hidden` private, `Sees<C>::v` is 1 inside a member or friend of `C` (0 with
  clang and GCC), and 1 from then on everywhere.  The arguments of a partial specialization are substituted with the access of
  the place that asked.  *Validate:* a `cxx/run` program whose value tells.
- [ ] **R24-110 [R] Symbols that differ from clang's**, so that they do not link with its objects.  First analysis:
  `std::visit`'s return type has `EOSF_` where clang has `EOSG_` (libstdc++), and `decltype(t.n, A())` is `cl1AE` for
  `cv1A_E`.  `-fsema2`: `requires Sm<decltype(a)>` of a generic lambda is `SmIS1_E` for `SmIDtfp_EE`.  First analysis: `decltype(vz<T>)` in a
  signature is `DT2vzIS0_EE` for `Dt2vzIS0_EE`.  Reported by a reviewer,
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
  `cxx/run/static-local-of-uncalled-function-template.cpp` with `-fsema2`, `vtest --msvc-root`.
- [ ] **R24-129 [R] sema2: `<chrono>` costs 3.71 G instructions against the first analysis's 2.03** (`vpp -fsyntax-only`,
  libstdc++; peak memory is 14-35 % lower on every header).  *Validate:* `perf stat -e instructions:u`.
- [ ] **R24-135 [R] C++, first analysis: static members of an explicit specialization nothing uses are not emitted.**
  `template <> struct Y<long> { static inline int v = f(); };` never calls `f` when nothing uses `Y<long>`; clang and `-fsema2`
  do, it is an ordinary class.  The analysis makes such a class, and one nested in it, only at its first use.  *Validate:* a case in
  `cxx/run/temp.inst-unneeded-static-members.cpp`.
- [ ] **R24-136 [R] sema2: initializations that do not run.**  A static data member of a class template that only a function
  nothing calls uses, `inline int g() { return C<int>::v; }`: its definition is required ([temp.inst]/4), and clang runs its
  initialization.  And `template <> inline int v<int> = f();`, which is no implicit instantiation, when nothing uses it.  *Validate:*
  `cxx/run/temp.inst-unneeded-static-members.cpp` without its `-fno-sema2`.
- [ ] **R24-139 [P, reviewer] C++, first analysis: the virtual table of `W<int>::N::D<char>`**, of a member template of a member
  class, is left undefined after `extern template struct W<int>;`.  *Validate:* `cxx/abi/extern_template_first`.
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
- [ ] **R24-160 [R] A debugger cannot read a coroutine's variables**: they are in the coroutine's frame, which no location in
  `CodegenDebugLocal` describes; `.resume` names them without a place, and has neither the parameters nor `this`.  Validated by:
  a `debug-values` program stopped in a coroutine after a suspension.
- [ ] **R24-161 [R] C++ (sema2): a class with a virtual consteval function whose table is needed does not compile** ("a C++ function of
  the C lowering"): `struct S { consteval virtual int c() const; virtual int d() const; };`.  clang gives such a function no slot, GCC an
  empty one.  Validated by: a `cxx/run` program that calls `d` through the table; its `_ZTV` is clang's.
- [ ] **R24-140 [P, read only] C++, first analysis: `unit_local` answers "no" for an entity while it is asking about it**, to end a
  cycle; another entity of the cycle may keep an answer that rests on that.  *Validate:* a program whose symbols show it.
- [ ] **R24-141 [R] C++, first analysis: which static members a program needs is not always found.**  `-fsema2` has all three right.
  A static data member defined outside its class that only a default argument uses, `static int fd(int q = A::d)`, is not
  defined: a link error.  One used only by the constructor of a member class whose objects nothing needs, or by a virtual function
  of a class nothing constructs, is initialized; clang's is not.  And `int u = A<int>::x;` reads 0 when `x` is initialized by
  code, which runs later; clang runs it first (unordered in the standard).  *Validate:* `cxx/run/temp.inst-unneeded-static-members.cpp`.
- [ ] **R24-125 [R] C++: an ABI tag of a variable is missing from the name of a closure in its initializer**:
  `[[gnu::abi_tag("t3")]] inline int iv = ret([] { return 1; });` names the closure `2ivM...`; clang has `2ivB2t3M...`.
  *Validate:* `cxx/mangle/closure-member-initializer.cpp`.
- [ ] **R24-124 [R] C++: temporaries bound to a member of an extended aggregate are destroyed too early.**  With
  `struct R { const D &r; };`, first analysis: `const R &l = R{D(9)};` and
  `static const std::initializer_list<R> &m = {{D(3)}, {D(4)}};`; `static const R (&z)[2] = {{D(8)}, {D(9)}};` crashes the
  program.  Both analyses: `static R s = c ? R{D(3)} : R{D(4)};`.  *Validate:* `cxx/run/class.temporary-subobject-extends-whole`.
- [ ] **R24-142 [R] sema2: three overload and template gaps found in the review of #1638**.  A noexcept function does not match
  `template<class U, auto (*P)(U)> struct I<P>`, and the primary template is taken silently.  Valid code refused: the fold
  `(vc<T>>...)` of a pack of one, and a call with `{C(), D()}` of overloads with `initializer_list<A>` and `initializer_list<B>`
  (B derived from A, C and D from B).  Also `vm<int>=7;` as a statement is refused as "does not analyse this statement yet", where
  clang asks for a space.  *Validate:* `cxx/run` programs under `-fsema2`; 
  `diag/cxx-template-argument-list-closed-by-assignment-statement.cpp`.
- [ ] **R24-143 [R] sema2 at C++17: `<functional>`, `<regex>`, `<unordered_map>` and `<filesystem>` are refused** ("attempt to use a
  deleted function"): access through a class template befriended by a member template declaration, `template<class U> class Bs {
  template<class> friend struct P; Bs() = default; ~Bs() = default; Bs(const Bs &) = default; };` with `struct P : private Bs<U>`,
  copied.  Also `struct G { int *p; G(const G &) = delete; }; G g{&n};` is an aggregate in C++17.  *Validate:* the headers with
  `-fsema2 -std=gnu++17`.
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
- [ ] **R24-128 [R] sema2: a trailing-return-type does not see the closure's copies**: `[x]() -> decltype((x))` returns
  `int &` for `const int &` ([expr.prim.id.unqual]/2).  The first analysis is right.  *Validate:* a `cxx/run` program under `-fsema2`.
- [ ] **R24-127 [R] C++, first analysis: an unnamed pack of a variadic class template in a lambda is C's ellipsis**:
  `[]<class... T>(P<T>...) {}` with `template <class... T> struct P;` takes one argument and `...`, so two are refused.
  With `P<T>... p`, with a one-parameter `P` and in a function template it is right.  *Validate:* a `cxx/run` program.
- [ ] **R24-126 [R] sema2: internal error in `storage/model.cpp:4613`** for a function template whose lambdas capture a local
  array by copy.  *Validate:* a `cxx/run` program under `-fsema2`.
- [ ] **R24-112 [R] C++, first analysis: refused or not emitted, clang accepts.**
  `struct S { template <class T> static inline D a; };` without an initializer is never emitted (link error);
  `template int s<int>;` of a variable template declared static is refused; so is a friend defined in its class with a
  function-try-block; and a closure in the initializer of a static data member defined outside its class template, of a
  static member variable template, or of a member class's constexpr static member (`-fsema2` has all three).
- [ ] **R24-82 [R] `sdiv` of the minimum by -1 is the minimum in SPEC-vir.md, but x86-64's `idiv` traps.**  No C program shows
  it, since it is undefined there; a pass that trusts the specification would.  Guard it, or make it undefined.

**Counts as tier 3: missing features and diagnostics**

- [ ] **R24-5 [P, reviewer] `-fno-optimize-sibling-calls` is ignored by `tail-recursion.cpp`**, as are
  `disable_tail_calls` and `not_tail_called`: seen in `void` functions; a function returning a
  value kept its call.
- [ ] **R24-25 [P] `-Wformat` never warns in C on x86-64**: `format-check.cpp` returns early unless the target is
  Darwin or AArch64.
- [ ] **R24-29 [P, reviewer] JSON output is invalid when the source is not UTF-8** (SARIF shares the function);
  `#pragma diagnostic` state is lost after 4,096 changes.
- [ ] **R24-34 C++ syntax errors reported as unsupported**: `int x = a<3> 4;` gives "does not handle a declaration the
  parser kept as tokens yet" (`parser/declaration/simple-declaration.cpp`, left over from the first steps).
- [ ] **R24-37 Modules, contracts and reflection** are missing.  sema2 parses and checks a
  module unit but makes no code for it, and no compiled module interface is written or read, so every import fails.
- [ ] **R24-38 The C++ prefix path** ignores `-fsema2` and `-fcxx-dump` and bypasses the normal diagnostics output
  (`driver/compile.cpp`); found by reading.
- [ ] **R24-45 vlink options**: `-Map` and `--fatal-warnings` are accepted and do nothing (`ld/option-parse.cpp`);
  `v++ -s` is refused.
- [ ] **R24-63 The x86-64 kernel with vcc alone.**  It booted Debian on 2026-11-11, linked by another linker and with 25
  objects by clang: `.code16` and `.code32` (realmode, efi-mixed, the 32-bit vDSO, compat entry), AVX-512 in crypto,
  `.org` targets.  Open: those objects, linking with vlink, objtool without warnings, and a run on today's commit.
- [ ] **R24-69 [P, reviewer] Warnings of clang's `-Wall -Wextra` that vcc does not have in C**: `-Wstring-compare`,
  `-Wsizeof-array-argument`, `-Wsizeof-pointer-div`, `-Wempty-body`, comparisons that are always true, `1 < i < 3`.  15
  cases of `src/test/onboarding/` carry `known-gap` (the first was reproduced).
- [ ] **R24-70 [P, reviewer] Matrix types**: no code in the default C++ analysis, refused by sema2; in C `a[1][2]` and the
  `__builtin_matrix_*` functions are missing.  Also missing in C: `__scoped_atomic_*`, `__builtin_preserve_access_index`.
- [ ] **R24-83 [P] sema2 accepts an ambiguous conversion that binds a reference**: `S` with `operator T()`, `T` with `T(S)`,
  `const T &r = s;`.  By value it is refused (reviewer).
- [ ] **R24-92 [P] sema2 does not analyse `new auto(t)` of a type-dependent `t`**, nor `new auto(t...)`: a NewNode of a
  template has no place for the placeholder its instantiations deduce (`rules/expression/new-expression.cpp`).  Validate:
  `template <class... T> auto f(T... t) { return new auto(t...); }  int *p = f(1);`.
- [ ] **R24-116 [P, reviewer] sema2's internal error (owned.h:81) for `o.::~S()`**: clang: no member named '~S' in the global
  namespace (`destructor_call`, `rules/expression/destructor-call.cpp`: a qualifier of no components).
- [ ] **R24-117 [P, reviewer] sema2 accepts `using A = int[]; auto *w = new A{1};`** with `-fsyntax-only` and fails on it when
  compiling; clang: allocation of incomplete type 'A', GCC accepts it (`rules/expression/new-expression.cpp`).
- [ ] **R24-118 [P, reviewer] sema2: `template <class... U> struct Y<int(U......)>` matches no function type**, not even
  `int(char, long, ...)` (`rules/template/argument-deduction.cpp`).
- [ ] **R24-119 [P, reviewer] sema2 refuses a `static_cast` to a base's pointer to member that adds const to an array**:
  `static_cast<const int (B::*)[3]>(p)` of an `int (M::*p)[3]`; clang and GCC accept it ([expr.static.cast]/12; the
  `!as_array()` conditions of `member_pointer_cast`, `rules/expression/pointer-to-member.cpp`).
- [ ] **R24-133 [P] sema2: what the previous analysis already does (#1587).**
  `__PRETTY_FUNCTION__` prints the enclosing template's parameters as written, clang what they are in the instantiation
  (`generic-lambda-pretty-function`, `pretty-function-*`).  With `-mcx16` atomics of 16 bytes call `__atomic_load_16`,
  clang `__atomic_load` (`atomic-sixteen-bytes`; without the flag clang calls `__atomic_load_16`, the previous analysis
  does not).  Not analysed: `__builtin_bit_cast` of a pointer to member function
  (`bit-cast-member-pointer`), `sizeof(Z::x)` of an alias the parser cannot look into (`sizeof-member-of-opaque-alias`).
  Validated by: these tests without their `-fno-sema2`.
- [ ] **R24-134 [P] sema2: order and lifetime around temporaries (#1628).**  `f()[W().ar]`, `f()[p()]` and `*(f() + p())`
  evaluate the pointer operand first, since pointer + integer is stored with the pointer left ([expr.sub]/1: the first
  operand is sequenced before the second).  Not extended, so the reference dangles ([class.temporary]/6.6, /6.8):
  `auto &&b = static_cast<D &&>(static_cast<G &&>(D(6)));` and `const G &a = c ? (const G &)G(5) : z;`
  (`extended_address` stops at an lvalue).  *Validate:* a `cxx/run` program that prints the order.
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
- [ ] **R24-135 [R] sema2: accepted or worded otherwise than clang (reviews of #1587).**  `[x] noexcept([](int &) {}(x))`
  is accepted; `[*this] noexcept(...decltype((m))...)` and `[t]() noexcept(...decltype((t))...)` in a template are not const.
  `reference-member-default-used` has lost clang's note on the implicit constructor of `Derived`, and
  `static-member-initializer-instantiated` says "explicitly-specified" of deduced arguments.
- [ ] **R24-150 [P] sema2: coroutines, from the review of #1649.**  The code for destroying a coroutine grows with live
  objects times suspension points (800 objects: 4.2 MB, clang 1.4 MB).  `(co_yield a, ...)`, a fold expression over a
  yield, is refused by the parser.  `alloca` in a coroutine is refused with a message about variable length arrays.
  Each with a run test.
- [ ] **R24-149 [R] sema2: from the review of #1648.**  `__builtin_clear_padding` leaves the padding of `_BitInt(9)`, `_BitInt(65)`,
  `_Complex long double` and a three-lane vector's fourth lane.  In a generic lambda, `decltype` of a structured binding of the
  template around it is refused.  An assignment through a base of a union's inactive member is no constant expression
  (`struct D { int q; }; struct Y : D { int v; }; union U { int a; Y b; }; constexpr int f() { U u{1}; u.b.q = 6;
  return u.b.q; }`: `locate_assigned` does not go through the derived-to-base conversion).  An array or pointer is taken for a `bool` template argument,
  `noexcept` or `explicit`, which clang refuses.  Each with a run test.
- [ ] **R24-84 [P, reviewer] `struct C::m y;` is not checked for access**, in either analysis.
- [ ] **R24-85 [P] C: a wrong `-Wreturn-type`** where a call that does not return is inside an expression:
  `int z = ({ die(); 1; });`.
- [ ] **R24-86 [P, reviewer] What only the default analysis gets wrong; it goes with the switch to sema2.**  Refused though
  valid: `B f(B *b) { return *b; }` with a private destructor; a constructor template's specialization before its own
  definition; explicit instantiation of a member conversion function defined outside the class.  Accepted though invalid:
  `throw B()` and `new B[3]` with a private destructor; `enable_if` that fails on a conversion function; a static member
  called through private inheritance; undeclared names in templates never instantiated; `= delete`, `noexcept` or
  `[[noreturn]]` added by a redeclaration; `static` on a member template outside its class; a friend defined in two
  classes; a `&&` member called on an lvalue; `offsetof` of a private member.
  Also refused: a constructor of a class with a parameter pack as a deduction guide of it, a static local of a function
  template as a template argument, an unnamed handler that catches a class by value, `auto &&` deduced from an implicitly
  movable operand in C++23, an `ext_vector_type` of 3 elements.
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
- What `sema2` lacks before it can be the default: debug information, and the rest of
  `doc/PLAN-sema2-migration.md`, "Switching".

**Tests** (the gates rest on them: G0)

- [ ] **R24-19 [P] vtest suites ignore `VROOM_WORK`**, while `fetch-testsuites.sh` writes to the main checkout's `work/`.
- [ ] **R24-49 vtest: failures that count as passes**: with several suites in one run, a failing suite whose log says
  "fetch-testsuites" becomes SKIPPED and the exit status is 0 (`suite.cpp`; `vtest --tests` is not affected); nine suites
  return 0 instead of 77 on a host they cannot run on; tests with PASS_REGULAR_EXPRESSION ignore the exit status.
- [ ] **R24-50 Tests that never run in CI**: gcc-dg and gcc-execute (no workflow fetches the gcc suite), sema2-run,
  sema2-claims, vir-diff, the package tests, the runtime library, and the MSVC cross, run and judge jobs (`if: false`).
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
- [ ] **R24-41 Before `sema/` is deleted**, seven of its files must move, because the lexer, parser, driver and
  preprocessor call them: `intro/diagnostics`, `basic/fundamental-types`, `ext/clang/cpp-attribute`,
  `ext/clang/feature-checks`, `ext/gnu/attribute`, `pragmas` and `pragma-diagnostic`.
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
- [ ] **R24-91 No recorded speed of the C++ front end**: the script that measured it is gone.
- [ ] **R24-64 `src/diag/` below the preprocessor**: a source-map interface in place of `frontend/pp/pp-internal.h`, and the
  assembler, linker and driver reporting through it (doc/DECISIONS.md).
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
- [ ] **R24-56 Code nothing uses**: `frontend/cplusplus/ext/clang/feature-checks.inc` (1,793 generated lines;
  `tools/gen-cplusplus-data.py` writes it there and not to the copy in use, `parser/ext/clang/`),
  `include/frontend/library-builtins.inc`, `frontend/c/builtin-sema.inc`, the AST nodes `AstNodeCallInto` and
  `AstNodeResultObject`, and `vcc_catch`.
- [ ] **R24-57 The C header cache costs a single compile a quarter to a third of its instructions** on small files
  (547.8 M against 381.0 M; none on SQLite) and helps only `--batch` (360 M against 594 M for 40 files): turn it off
  outside `--batch`, then decide whether 3,400 lines are worth it.
- [ ] **R24-58 One answer table for `__has_*`**: `ppdata.inc`, `-x86` and `-win64` repeat each other (3,856 rows, no two
  answers differ), and C++ has two more sets, for `-E` and for compiling, which disagreed on 1,021 of 3,611 questions.
- [ ] **R24-59 VEX rows that follow from the SSE row**, 99 of 132 in `arch/x64/as`.  *Validate:* `vtest vas-obj`.
- [ ] **R24-60 C through the shared VIR library**: the owner's decision of 2026-12-08 (doc/DECISIONS.md), 13,000 to 18,000
  lines fewer by a rough estimate.
- [ ] **R24-61 x86-64's own passes to `arch/x64/vir/`**: `lane-moves`, `vector-constants`, `lane-division`,
  `float-extremes`, `load-sink`, `wide-products`, `rotate-form` and `address-sink` act on x86-64 only but are in
  `vir/pass/`.  Needs a pass list per target first (from #1574).  *Validate:* `vtest vir-shape vir-equiv`.

## Test infrastructure

- [ ] **T-sema2-later-editions No run judges the C++23 and later programs of `cxx/run` under sema2.**  `vtest
  sema2-programs`, and `sema2-run` with it, takes C++20 programs only: `class.copy.elision-deduced-return`,
  `expr.const-immediate-in-constant-initializer`, `expr.prim.lambda.static-attributes`, `sema2-auto-decay-copy`,
  `sema2-constexpr-without-constant-result`, `sema2-explicit-object-assignment`, `sema2-explicit-object-parameters`,
  `sema2-several-subscripts`.  A row of `cxx/sema2/programs.tsv` for one of them (`class.copy.elision-deduced-return`)
  is guarded by nothing, and `--bless` drops it.  *Validate:* `vtest sema2-programs` lists them, and `--bless` keeps
  their rows.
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
  (`DpS3_`), clang `DpRKT_` (constraint_rebind does not rebind packs).  A null glvalue's `typeid` does not throw
  `std::bad_typeid` yet.
  *Validate:* a cxx-run case per defect (the mangled name against clang's; `typeid` of a null glvalue throws).
- [ ] **T-packages-libstdcxx v++'s default C++ library, libstdc++, does not compile Stockfish (as of the review).**  Its headers are found as
  clang does (db61d8928b).  The stop at `bits/ostream_insert.h:98` ("the rules of [temp.dep.candidate] are not
  implemented yet") is fixed by 5c4f7abf33 (`src/test/cxx/run/enumeration-operator-declared-after-template.cpp`); the Stockfish
  sources were not rechecked since.  The Stockfish port still uses `-stdlib=libc++` (`packages/ports/stockfish/portfile.cmake`).
  *Validate:* remove the flag from packages/ports/stockfish/portfile.cmake and `vtest --tests -R packages.stockfish`.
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
  unknown import are exec'd, `VTEST_EXEC=1` execs all).  Known gaps are `vcc-xfail-darwin:` in the sources of
  `src/test/vcc` (27).  Single-threaded `vtest` is still ~250 s, against a 30 s goal: `dwarf` (73 s), `vir-roundtrip`
  (69 s) and `cfi` (58 s) spawn llvm-dwarfdump or a child per case, `stress` 13 s, `cxx-prefix` 8 s, `cxx-run` 11 s
  (2.9k programs: 1.7 ms build, 1.8 ms fork and run each).  The Mac failures this list named are xfail in the table in `suite.cpp`
  (d2d4ae8b44, 2026-12-15; the suites that compare against Linux output are xfail on that host as a whole).
  Not ported: the asan and tsan macos entries (still `src/scripts/vcc-ctests.py`), `NAME.darwin.expect`.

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
- C++, the old analysis: `c ? a : b` of vectors with a condition whose lanes
  are not 0 or -1 selects by some of their bits; clang and `-fsema2` test each
  lane against 0.  Validate: `src/test/cxx/run/sema2-vector-operators.cpp` with
  `c` of lanes 1 and 2.
- arm64: no outline atomics (`-moutline-atomics`, clang's Linux default).
- Darwin: variadic vector arguments.
- Assembler: `.loc` rows in a subsection > 0 out of address order,
  `-fdebug-compilation-dir`.
- Warnings not modelled as clang: parts of -Winteger-overflow,
  -Wunused-variable/-function/-value, -Wconstant-conversion,
  -Wliteral-conversion, -Wbitfield-constant-conversion, -Wextra-tokens,
  -Winvalid-pp-token, `#pragma GCC warning` from `_Pragma`; assignment to a
  multi-component swizzle.

## C++ front end: review findings of PR #1446 not fixed there
Each was checked against the code; none is a regression of the PR.  Validated
by a test in src/test/cxx/run or the cxx-sema suite when fixed.
- Access of a default template argument in a template head is not checked
  at all (`class C { static const int n = 1; }; template<int = C::n> struct F;`
  is accepted, clang: private).
- Cast recovery in constant evaluation (`without_address_casts` retries) repeats an
  operand's side effects (`(char*)p++ == (char*)(a+1)` in a folded arm), and
  compares an `IntegralToPointer` result at the integer's width, not the
  pointer's.
- `fold_subsumes` (partial-ordering.cpp) ignores the unexpanded packs of a
  fold ([temp.constr.fold]); the argument hash of a parameter mapping hashes
  the expression's type, not the converted argument (`X<1,T>` vs `X<1u,T>`).
- A second definition of an explicit specialization's member that replaced the
  class pattern's is not rejected as a redefinition (specializations.cpp,
  first_declaration stays in the pattern).

## C++ front end: review findings of PR #1454 not fixed there
Each was checked against the code; fix with a test in src/test/cxx/run.
- Alias template CTAD matches the alias's target against the guide's deduced
  class, not its parameter types ([over.match.class.deduct]/3): `template<class
  X, class Y> struct P { P(X, Y); }; template<class T> using A = P<T, int>;
  A a{2.5, short{3}};` is refused (clang: P<double, int>).
- An empty explicit template-argument list before C++20's ADL rule
  (`f<>(N::A())` with no `f` declared) is not an ADL call: `written` is empty
  there, so postfix-expression.cpp's ADL branch is skipped (also in C++20).
- A static local of an inline constructor with virtual bases belongs to the
  base-object variant only (`symbols[function]`): when only the complete-object
  variant is emitted its unreferenced static and guard are not claimed
  (definitions.cpp, static-storage.cpp).
- cxx-sema `inst-failed` (suite-cxx-sema.cpp): a use whose instantiation failed
  is dropped when clang accepts it, though the inner error may have no analysis
  record of its own (class instantiation analyses members directly): suppress
  only when another compared record accounts for it.

## C++ front end: review findings of PR #1478 not fixed there

- [temp.local]/9 at instantiation: "a member of a non-dependent base hides the
  template parameter's name": `struct B { typedef char T; }; template<class T>
  struct D : B { T x; }; static_assert(sizeof(D<long>) == 1);` (and `using enum T;`
  with `enum T` in B, CodeRabbit on #1478) is valid; the instantiation looks the name
  up as the parameter.  The definition-side check (dependent-using-enum.cpp)
  resolves it by lookup in the non-dependent bases already.  Validated by the
  program above in src/test/cxx/run.
- [enum.udecl]/1: the definition check does not run for a member function
  template defined outside its class (`struct S { template<class T> struct A{};
  template<class T> int f(); }; template<class T> int S::f() { using enum A<T>; }`,
  clang rejects: S::A is dependent), nor for a member of a class template
  (`template<class T> int W<T>::f() { using enum T; }`); only namespace-scope
  definitions are checked (CodeRabbit on #1478).  Validated by src/test/diag
  with the lines.
- [enum.udecl]/1: a member alias template of the template being defined
  (`template<class U> using A = U; using enum A<T>;`) is not judged at the
  definition (clang rejects it: the alias is T); the instantiation analyses it.
  Validated by src/test/diag with the line.
- An explicit specialization naming a member the specialization does not have
  (`template<> struct X<int> { using enum X<int>::F; };`, F only in the primary)
  is accepted; clang: unknown type name.  Validated by src/test/diag.

## C++ front end: review findings of PR #1469 not fixed there
Each was checked against the code or the reviewer's trace; none was introduced by
the typed-handle conversion, and each needs its own test (src/test/cxx/run or diag).
- Modules: `ItaniumMangler::mangled_name` refuses every name of a unit with any
  module keyword; only names attached to a named module need the module-name
  rule (an entity has no attachment mark yet, symbols.cpp).  `export const int x`
  gets internal linkage (`const_object` ignores `exporting`), and an exported
  namespace's `static` declaration passes (the head scan stops at the brace).
- Defaulted comparison (defaulted-comparison.cpp): a defaulted relational
  operator ignores a direct friend `operator<` that wins once the defaulted
  member is excluded; its secondary operator accepts an explicit `operator
  bool` result; a defaulted `auto operator<=>` is synthesized from `==` and `<`
  (clang deletes it); an explicit `constexpr` on the C++23 success path is
  cleared by `constexpr_compatible`; an unrelated `<=>` declaration blocks
  synthesis (the lookup is by name, not by the overload result).
- Coroutines (coroutine-definition.cpp): a viable deleted `promise_type(int, int)`
  falls back to `promise_type()`; `get_return_object()` and
  `get_return_object_on_allocation_failure()` results are not checked against
  the return type; a `operator delete(void*, int)` passes for the usual
  deallocation function; the nothrow allocation check compares by spelling,
  not `std::nothrow_t`'s identity; awaiter members are called on the prvalue
  (clang: an lvalue); an await-expression in a decltype operand inside a
  discarded branch is accepted.
- Constructor and member requires-clauses are evaluated before the
  parameters are declared (class-specifier.cpp, `member_declarator_constraint`):
  `A(int x) requires(sizeof(x) == sizeof(int))` sees an outer `x`.
- Variable templates (variable-template.cpp): redeclarations are merged without
  comparing requires-clauses.
- Class template argument deduction (postfix-expression.cpp): the aggregate
  candidate probes elements with `implicit_conversion` (no conversion
  functions), and is formed although a written guide exists.
- `__builtin_strlen(&z)` of a scalar has no extent: `evaluate_builtin_fold`
  reports `NotConstant`, which `BuiltinFold::String` maps to a rule failure
  (constant-evaluation.cpp); it should be Unknown.
- cxx-sema `--by-std` runs the judges unforked (suite-cxx-sema.cpp), so a
  compiler fault ends the harness; the children would have to hand their
  tallies back.

## Tier 1: silent wrong code

- [ ] **arm64: `-fpatchable-function-entry` is accepted and ignored.**
  Implemented for x86-64 only (`pfe_n`; `-fcf-protection`, `-mfunction-return=`
  and `-mretpoline-external-thunk` are x86 options).
  *Validate:* a function's nops and `__patchable_function_entries` against
  clang's.

- [ ] **arm64: asm flag outputs (`"=@cc<cond>"`) are refused** ("an output in no register or memory"); x86-64 has them.
  *Validate:* `src/test/vcc/asm_flag_out.c` with an arm64 branch.

- [ ] **A job that fails inside `pp_open` keeps its region set** (CodeRabbit on
  jdahlin/vroom#1234).  Any `job_fail` there (a region or arena that cannot be
  had, an allocation in `header_cache_signatures_get`) longjmps past
  `pp_close`, so the set never returns to its pool (and the signature buffer
  leaks).  Needs cleanup of a partly opened preprocessor, not `pp_close`.
  *Validate:* failing allocations: the pool's size stays flat.
- [ ] **T-darwin-cxx-eh C++ `catch` is left out for arm64-apple-macos.**  A handler compiles without an error and
  is not in the output: no landing pad, no personality, no `__cxa_*` call, so an exception passes `caught` by:
  ```
  void may_throw();
  int caught(int a) { try { may_throw(); } catch (int e) { return e; } return a; }
  ```
  `v++ --target=arm64-apple-macos -std=c++20 -O0 -S`; aarch64-linux-gnu has them.  A destructor's cleanup on the
  exceptional path is missing too.  Until Darwin has exception tables, such a function has to be refused.
  Validate: that refusal, or the program run on macOS.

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
  *Validate:* the Windows x64 run of `tcc/95_bitfields_ms` passes (XPASS: remove
  its `drop` row in `src/test/tcc-tests2/skip.tsv`).
- [ ] **x86-64: `naked` functions** [C].  `__attribute__((naked))` is not
  implemented for x86-64: the body gets a frame, so the asm's `retq` sits
  inside it; on Windows the epilogue checker (`vcc-win64.py --seh`, gone) flags
  `vcc/dead_results` (`XFAIL`, stage seh; the function is never called).
  *Validate:* the Windows epilogue check of `vcc/dead_results` XPASSes.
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
  frame function's last row CFA=W29+16 with W29/W30 saved.  Left: Darwin
  (`__eh_frame` or `__LD,__compact_unwind` in the Mach-O writer), the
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
  sema2, 896 with the old analysis; clang's was not measured.  *Validated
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
- [ ] **Strided accesses are vectorized a lane at a time**: `a[2 * i + 1] = a[2 * i] + 1` is
  1.5 times faster with clang, which loads whole vectors and shuffles; ours has a load and an
  insert for each lane, so `strided_lanes_pay` (`vir/pass/vectorize.cpp`) leaves the loop scalar.
  The review of #1589 measured this loop faster on our lanes too, at every alignment of the code
  (0.95 to 1.06 cycles an element, scalar 1.10 to 1.60); the first measurement found them equal
  (0.24 ns), and `o[3 * i] = a[2 * i] * 2` slower on lanes or equal.
  Validated by `residue` of `test/vcc/vir_vector_stride.c` in `vir-x86`'s `vectorized` list.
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
- [ ] **Builtins**: doc/PLAN-builtins.md; `src/scripts/vcc-builtins.py` lists clang's that vcc does not know, and
  `src/test/builtins/consistency-failures.txt` the known inconsistencies (22 lines).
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
- [ ] **Predefines for other flags**: `-m32`, `-fstack-protector*`, `-fsanitize=*`, `-fexceptions`, `-fopenmp`, `-fblocks`,
  `-mbranch-protection` and `+sve` define nothing, on purpose where vcc does not implement them.
  *Validate:* a vtest suite, `v++ -dM -E` against clang's recorded answers for targets and flags.
- [ ] **Hard-coded paths**: Homebrew LLVM 23.1.4 resource dir
  (`src/frontend/pp/ppdata-predef.inc`, line numbers moved), CommandLineTools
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
- [ ] **vlink options**: left `--emit-relocs`, `-rpath`/`DT_RUNPATH`, `--sysroot`.  *Validate:* `vtest vlink-opts` per option.
- [ ] **vlink dynamic output**: executables and `-shared` work on x86-64 (`vtest vlink-dyn`).  Left: arm64; general- and
  local-dynamic TLS in shared objects and against their symbols; versioned
  references (`foo@V`); `--gc-sections` with shared objects.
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
- [ ] **macho.cpp**: DWARF dropped (`src/platform/darwin/macho.cpp`), `.eh_frame` to
  `__TEXT,__const`, no compact unwind, no `MH_SUBSECTIONS_VIA_SYMBOLS`,
  `LC_BUILD_VERSION` fixed at 11.0 (`src/platform/darwin/macho.cpp:885`).
  Without the flag ld64 cannot replace a weak definition of vcc's by a
  strong one ("duplicate symbol").
  *Validate:* T3 (`ld64 -dead_strip` removes an unused function;
  `dwarfdump` / lldb line lookup; `-mmacosx-version-min=14.0` in
  `otool -l`); `vtest abi` for `pragma_weak` on the host (its xfail goes).

### Driver (`driver/`)
- [ ] **No macOS link driver, no crt/sysroot discovery there** (`src/driver/`
  has `link-linux.cpp` and `link-mingw.cpp` only; Linux finds crt and sysroot).
  *Validate:* T11 `vcc hello.c -o hello` on aarch64 Linux (qemu-user) and
  macOS; then an autoconf project (e.g. GNU hello) and a CMake project
  configure and build with `CC=vcc`, tests pass.
- [ ] **Options accepted and ignored** [P] (`driver/cmdline.cpp`): `-fsanitize=*`, `-flto`, `-ftrapv`, `-coverage`,
  `-mcmodel=large`, `-fopenmp` pragmas, unknown `-W`.  Every option is implemented, ignored with a written reason, or an
  error.  *Validate:* T11, with a table made from clang's option list.
- [ ] **Missing**: `-save-temps`.  (`-print-*`, `-v`, `-###`, `-shared`,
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

- [ ] **IPA constant propagation.** A static function's parameter that every
  call passes the same constant is that constant in the body (clang's IPSCCP,
  gcc's IPA-CP), noinline functions included: `__builtin_constant_p` of it is 1
  and branches on it fold.  VIR inlines once-called statics (walker,
  `fn_once`); calls it keeps see nothing of their arguments.
  *Validate:* `vtest inline`: `gcc/gcc.dg-ipa-pr92497-1` turns from xfail to
  XPASS (its `xfail` row in `src/test/inline/skip.tsv` goes).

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
- [ ] **One set of data structures in `common/`** (restructure 2026-11-09).
  Merged so far: `vreserve` (4 copies), `vregion` (as + object writer),
  `vbuffer` (pp diagnostics + fixdep).  Still side by side in `src/common/` and `src/include/common/`: the
  buffers `vbuffer`/`vbuffer`/`vbuffer`/`vbuffer`/`vbuffer` (they differ in OOM
  behaviour: abort, sticky flag, bool) and `tbuf.h`; the arenas `vregion`
  (offsets) and `varena` (pointers); the hashes `vhash_string`/`vhash_string`.
  Still in their component, tied to its state: ppdriver's `buf` (first
  16 MB from a per-job vjob_region), cc's `vec` (inline storage, frozen into
  `c->lists`), ld's block arena (process-wide list, generations), as's
  `.req` hash, objcopy's StrTab and the object writer's symbol table.  One
  OOM policy for code in a long-lived process (fail the request, never abort) decides
  the buffer.  *Validate:* outputs byte-identical (objects, `-S`, `-E`),
  `vtest vcc`, `vtest vas-obj` (`vbench.py` is gone).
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
- [ ] `-g -O0` with `-fvir-cxx`: a named return object built in the caller's
  storage has no location (CodeRabbit on #1147); validate with
  `vtest debug-values` on an NRVO local.
- [ ] `-g -O0` with `-fvir-cxx`: locals of a statement expression in a
  variable length array's bound are not described (CodeRabbit on #1147);
  validate with `vtest debug-values`.
- [ ] vas: EVEX byte and word rows (`vpsubb`, `vpaddusb`, ...) accept an embedded broadcast `{1toN}` that clang rejects (CodeRabbit on #1163); validate with a `vtest vas-obj` case of the rejected forms (`vas-enc.py` is gone).
- [ ] `-fvir-cxx`: wide-vector aggregates passed through `...` go in ymm registers, clang passes them on the stack; unsigned 64-bit conversion from x87 sets a spurious invalid (CodeRabbit on #1163).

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
- [ ] **-O1 debug info: a loop counter that `induction-offsets` strength-reduces has no value.**  The pass
  (`vir/pass/induction-offsets.cpp`) replaces `i` by the byte offset `i * 4`; debug info has no expression
  that says `offset / 4`, so gdb prints `<optimized out>` for `i` at -O1 (and -O2 when the pass fires).
  `src/test/debug-info/optimized-counter.c` runs at -O2 only for this.  Validated by: it at -O1 too.

- [ ] **C++ x86-64 -O0 symbol attributes.**  Programs of `src/test/cxx/run` marked `cxx-run-xfail` with
  `cxx-run-xfail-levels: 0` have a `NAME.symbols` that is clang's -O0 list on x86-64 and vcc's object differs:
  `__cxx_global_var_init*` of an inline or template static variable is not in the variable's COMDAT group,
  `_ZTH` (thread-local wrapper), inline variables and member functions of templates with
  `-ffunction-sections` lack their group, a constant `static` that clang emits (`_ZL1c`) is not emitted, and
  `__clang_call_terminate` is not defined where clang's would be (the tests that flag `cxx-run-symbols-differ` or
  `cxx-run-local-names-differ` have no `.symbols`).  Validated by: `vtest cxx-run -O 0` XPASS on each.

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

## C++ layout: Microsoft's vbptr/vtordisp layout for classes with virtual bases (2026-12-13, CodeRabbit on #1315)
A class with virtual bases keeps the Itanium layout on x86_64-pc-windows-msvc
(`class_definition_body`): vcc's own sources need it to compile, and the
lowering's vtables and base offsets follow it, but it is not cl.exe's
(`struct B { virtual int f(); }; struct D : virtual B { int y; };` is 16 bytes
here, 24 for clang), so such a class does not interoperate with MSVC-built
code.  Write the vbptr/vtordisp layout in `abi/microsoft/layout.cpp`, then
refuse (impl.msvc.layout) what it does not cover.  Validated by
`vtest cxx-target` fixtures checked against clang's sizeof/offsetof.

## C++ layout: empty-subobject records at provisional virtual base offsets (2026-12-12, CodeRabbit on #1306)
The Itanium layout's prepass (`abi/itanium/layout.cpp`, `with_primary_chain`)
records a virtual base's empty subobjects at the offset it has through the
primary base chain; `place_with` may move that base later without removing
the records.  Reported case: `struct E{}; struct F:E{}; struct V:E{virtual void
f(){}}; struct A:virtual V{int x;}; struct N:virtual V{}; struct C:virtual A,
N, virtual F{};`: clang places V at 8 and F at 0, ours would put F at 20.
Resolve claim ownership before recording, or update the records on a move.
Validated: that case in `src/test/cxx/run` (offsets printed as clang++'s), and
`vtest cxx-sema` layout no worse.

## C++ sema: a friend member function's access is granted by name, not by overload (2026-12-12, CodeRabbit on #1306)
`friend void A::f(int);` with `A::f(double)` also declared grants the
parameter types of `void A::f(B::T) {}` (T private, T = double) in
`has_access` (class-specifier.cpp, `friend_function_head`): the head holds
the name and scope only, the overload is not resolved yet when the
parameters are analysed.  clang rejects it.  Resolve the overload first and
check the tentative access against the selected function.  Validated: a
`src/test/diag` case with the two overloads (clang: private member), and
`src/test/cxx/run/friend-member-parameter-access.cpp` still accepted.

## C++ front end: a class template member's syntax error fails its instantiations (2026-12-12)
`template<class T> struct S { typedef int a b; }; S<int> s;`: the member is
an `Erroneous` node, its error reported at the definition; an instantiation
of `S` is ill-formed for it (class_specifier), so `S<int> s` is too, where
clang drops the member and accepts the use
(SemaCXX/cxx2d-pack-indexing-template-ext-diags.cpp:44, `TT...[0]<int>`).
Dropping every `Erroneous` member in an instantiation is wrong the other
way: a member the parser refuses by a rule on its form
(`violates_whatever_the_names`, `W operator++(int) = default;`) is one
clang reports again in each instantiation and its uses fail
(cxx2d-defaulted-postfix-operators.cpp:51).  Record on the node which kind
of failure made it and drop only syntax errors.  Validated: both tests'
declarations as clang's, cxx-sema no worse.

## C++ front end: a lambda in a static member's definition outside its class template (2026-12-24)
`template <class T> Timer Q<T>::shared = {1, [](auto) { return 1; }};` with
`shared` declared `static Timer shared;` is refused where it is instantiated
([temp.inst], caused by [expr.prim.lambda]).  Validated by the form added to
`src/test/cxx/mangle/closure-member-initializer.cpp`: clang's symbol is
`_Z3useIN1QIiE6sharedMUlT_E_EEvS3_`.

## C++ front end: unexpanded packs in a template's lambda or block body (2026-12-12)
`[](Args *...a) { return f(a); }` in a template's definition (the same
with a block literal, `^(Args *...a) { ... }`): `a` is a pack that no
expansion covers, which clang reports at the definition ("expression
contains unexpanded parameter pack", [temp.variadic]/5); the analysis has
no such check and accepts the template when it is not instantiated
(CXX/temp/temp.decls/temp.variadic/ext-blocks.cpp:41).  Check each
full-expression of a template's definition for a pack name outside an
expansion.  Validated: that test's declaration ill-formed as clang's, a
gram test with a lambda, cxx-sema no worse.

## C++ front end: out-of-class member classes instantiated with their class (2026-12-12)
`template<class T> struct A<T>::B::C : A<T> { M m; };` is instantiated
while `A<char>` itself is (define_template_member from the class's
instantiation), when `A<char>` is still incomplete: the base is not
searched, and `M` finds `B::M` instead of `A<char>::M` (an ill-formed
member where clang accepts, cwg591's `A<T>::B::C` instantiated).  Clang
instantiates a member class's definition where it is needed complete
([temp.inst]/2-3); do the same, or attach the base after the class it
names is complete.  Validated: a cxx-run test of that form (base
member typedef shadowing an enclosing one), cxx-sema no worse.
The same holds for the member classes of member class templates
(`template<class T> template<class U> struct A<T>::B<U>::D { U x; };`,
CodeRabbit on #1312): `A<int>::B<void> b;` defines `D` and reports its
void field, which clang does not, as nothing needs `D` complete.  And
neither form is checked where it is defined: `struct A<T>::B<U>::D {
void x; };` (or cwg5xx.cpp:1241 and :1246's field of an incomplete
type of the current instantiation) is accepted until instantiated, where
clang rejects the definition (the non-dependent checks of
class-specifier.cpp's member analysis never run on this path).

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

## C++ direct builder: -Wpsabi on calls (2026-12-09)
`-Wpsabi` for a call that passes or returns a vector over 16 bytes
(x86-64) is found by `codegen_psabi_warn` walking the C bodies of the C
lowering; the direct builder has none, and the C lowering is gone (2026-12-13), so
the call sites, and the definitions of templates, inline functions and
constructors, are no longer reported.  (2026-12-13: the calls of named and
virtual functions are reported again, noted by the builder through
`UnitServices::psabi_call`; a virtual call at the start of its object, not at
the member name as clang.)  Left: the definitions of templates, inline functions
and constructors, and the calls of constructors.  `src/test/diag/psabi_x86_vector_cxx.cpp`
has the out-of-line definition and the calls (git history has the full test).

## C++ direct builder as the default: what it still refuses or changes (2026-12-09)
Found by CodeRabbit and the CI of PR #1165; each was compiled by the C lowering before
`-fvir-cxx=only` plus skip-body became the default.
- (Done 2026-12-09 for the complete-object destructor with virtual bases and a throwing member or base destructor (vir-direct-throwing-subobject-destructor).  Still refused: a throwing destructor in other positions, `destroying_subobjects` (`vir-build/cleanup.cpp`), array elements.)
- `src/test/builtins/consistency-failures.txt`: ~110 builtins (long double
  functions, `__sync_swap`, `__sync_fetch_and_min/max`, `__c11_atomic_fetch_min/max`,
  `__builtin_setjmp`, ...) are not compiled for C++ by the direct builder;
  listed so that a new one is an error.
- `src/test/cxx/sema/clang-failures.txt` rows 118-124: lowering regressions
  the gate accepts (typeid-ref `_ZTI1X`, ...), to be fixed, not kept.
- `__builtin_ia32_reduce_fadd_ph128/fmul_ph256` (C++, `vcc-x86intrinsics.py
  --stride 8`) are refused.

## C++ direct builder: -g without the C body (U2d, slice 1)

- `unavailable` on a function template is accepted (the flag is kept and
  merged on redeclaration) but a use of a specialization is not diagnosed:
  `unavailable_use` runs only for a one-function overload set
  (`sema/expression/postfix-expression.cpp`), not for the specialization a
  call selects.  Validate with an ill-formed `gram` case once it is diagnosed.
- `cmake --workflow --preset macos`'s `vlink-macho` step passes the candidate build as
  `--base`, so it checks that the 80 programs link and run, not that vld's
  output equals a reference's: build a base from the merge-base there once the macOS job's
  checkout has history (`vbench.py mkbase` is gone).

## C++ sema: an implicit deduction guide can't see the class's own member alias templates (2026-12-11)

`src/test/cxx/unsupported/ctad-guide-member-alias-template.cpp` (minimal,
library-independent; found via libc++'s `pair`'s CTAD, `std::pair{...}` or
`std::copy`'s internal `pair{...}`, discovered on a macOS CI run with a
different SDK's libc++ than this dev machine's).  An implicit deduction
guide ([over.match.class.deduct]/1.1) is the primary template's constructor,
moved to namespace scope.  A default template argument of that constructor
(`enable_if_t<CheckArgsDep<Dummy>::...>`) names a sibling member alias
template unqualified (`CheckArgsDep`); once the guide is synthesized, the
guide's own scope chain no longer runs through the class, so the name
resolves nowhere (`declared-templates.cpp`'s `template_type`,
`[temp.names]`).
- Tried and abandoned: declaring the alias template directly into the
  guide's scope (`bind_guide_member_types` in `deduction-guide.cpp`) gets
  past `CheckArgsDep` but then hits the same gap one level down for a
  nested class the alias template names (`CheckArgs`), and one level down
  again for that nested class's own member function templates — each is a
  separate `[temp.mem]`/`[temp.alias]` validity check keyed on walking from
  `current_scope` up through `Entity::Kind::ClassType` links to a true
  `Entity::Kind::NamespaceEntity` (`is_namespace`), which a guide's
  synthetic non-namespace scope chain breaks.
- A more general attempt: self-instantiate the class template with its own
  parameters as arguments (as `pattern_class`/`analyse_unused_templates`
  do, `instantiate_class` with `own_arguments`), then bind the needed names
  from that real, fully-analysed class by reference instead of
  re-analysing each member out of context.  This resolves `CheckArgsDep`
  and `CheckArgs` themselves, but a self-instantiation's own enclosing
  scope is not reachable to a genuine namespace either (confirmed with
  `instantiate_class`'s `EntityIndex scope = entity_table[ft.entity].enclosing;`
  and a debug dump of the `top` walk in `constructor.cpp`'s
  `member_template_declaration`), so `CheckArgs`'s own nested member
  function templates still refuse.  Fixing that means touching class
  instantiation's own scope-chain invariants, not just the deduction-guide
  code.
- Worked around for CI: the `macos` job now runs on `xcode-27` (SDK 27.2,
  matching this dev machine) instead of `macos-15` (Xcode 16.4's older
  libc++), which does not hit this construct in `copy_move_common.h`.
  Validate a fix with the three repros in order: the test above,
  `std::pair{&a, &b}` against a real libc++ `<utility>`, then
  `std::copy`'s use inside `__algorithm/copy_move_common.h`.

- C++ mangling of `pass_object_size` parameters: clang appends `U17pass_object_sizeN` to the parameter type (`_Z7size_ofPvU17pass_object_size0`); vcc mangles `_Z7size_ofPv` (found with src/test/cxx/sema pass-object-size.cpp; the function is flagged `GnuFlag::PassObjectSize`, per-parameter info is not kept). Validate with vtest cxx-mangle-unit.

- MSVC exceptions in vcc's runtime (`src/runtime/seh-handler.c`, `src/frontend/cplusplus/emit/ms-exceptions.cpp`), found by
  CodeRabbit on #1316 and not fixed there: (1) a reference catch binds to the copy the handler makes
  with the registered copy constructor, where it must bind to the thrown object (the handler cannot
  tell a reference catch from a by-value one: `HandlerType` adjectives carry it, to be read); (2) the
  original allocation of a thrown object is not released after a vcc handler caught it (cl.exe's
  `__CxxFrameHandler4` frees its own, vcc's `__cxa_allocate_exception` memory needs the same owner
  to be known); (3) a bare `throw;` rethrows the handler's copy while the new throw is dispatched
  (lifetime of the copy); (4) a copy constructor with defaulted parameters (`B(const B&, int = 71)`)
  is registered directly: the callback needs a thunk taking (to, from).  Validate with
  the Windows job's cxx/run run (`src/scripts/msvc-run-tests.ps1 -Compile`, doc/PLAN-msvc.md) over `except.*` and a test per item.

- [ ] **T-gcc-optimizer-gaps  gcc-dg / gcc-execute at -O1..3** (`vtest gcc-dg -O 2`, found 2026-12-14; the suites are registered at -O0): (1) constants not folded, so the `link_error`/`link_failure_*` call survives: gcc-dg torture/builtin-cproj-2, builtin-ctype-1, builtin-ctype-2, builtin-wctype-1, gcc-execute ieee/fp-cmp-6 and fp-cmp-9; (2) `__builtin_lceil`/`__builtin_lceill` are not builtins (torture/builtin-convert-1, -2, -3); (3) torture/pr94988 aborts at -O2 and -O3 (a miscompile).  Validated by: those tests passing at -O1..3, then registering the suites at all levels.
- [ ] **T-gcc-dg-xfail  the 33 gcc-dg xfails** (src/test/gcc-dg/skip.tsv, `xfail` lines): `--param`, `-minline-all-stringops`, C23 features (digit separators, tag compatibility, `__builtin_stdc_*`, `__builtin_clear_padding`), UCNs in identifiers, VIR slot/inline-asm limits.  Validated by: each line removed from the file with its fix.

## arm64 under vtest (found running the C suites for aarch64, 2026-12-14; src/test/*/skip-aarch64.tsv)

- [ ] **A64-vlink-more**: vlink's arm64 glibc executables lack TLS against symbols of shared objects (an error), `-static-pie`, BTI/PAC PLT entries.  All arm64 results were taken under qemu-aarch64, not on arm64 hardware.  Validated by: `vtest vlink-dyn`
  without `NAME.aarch64.` / static exclusions on an x86-64 host, and the arm64 CI job's runs.
- [ ] **A64-addc**: `__builtin_addc` family aborts on arm64 (gcc-dg/builtin-addc-1, xfail).
- [ ] **A64-fold-link-error**: gcc-dg/torture builtin-cproj-2, builtin-ctype-1/2, builtin-wctype-1 and gcc-execute ieee/compare-fp-3,
  fp-cmp-6, fp-cmp-9 leave a `link_error`/`link_failure` call at -O1..-O3 on arm64 (as on x86-64 at -O1+, see T-gcc-optimizer-gaps).
- [ ] **A64-lceil**: `__builtin_lceil` and `__builtin_lceill` are undeclared at -O1 and -O2 (gcc-dg/torture builtin-convert-1..3).
- [ ] **A64-pr94988**: gcc-dg/torture/pr94988 aborts at -O2 and -O3.
- [ ] **A64-bitint-long-double**: `_BitInt` <-> `long double` (binary128) conversions fail at every width (bitint float/*-long_double, xfail).
- [ ] **A64-tcc-95-bitfields**: tcc-tests2/95_bitfields prints different layout lines on arm64 than the x86-64 expectation; needs an arm64 expectation checked against clang.

- cxx-lint baseline (found by T8, 2026-12-14): `vtest --check lint` reports 196
  entries above `src/scripts/cxx-lint-baseline.json`: 104 in `src/test/codegen-units`, 70 in `src/bin/vtest` (the ported
  suites), a few in `src/port` and the codegen headers (`custom-module-namespace-function` counts doubled because
  the unit tests include them).  Kinds: modernize-use-designated-initializers, modernize-avoid-c-arrays, custom-no-conditional-operator
  (19), modernize-redundant-void-arg, modernize-use-auto, loop-convert, reinterpret_cast.  Fix the code, do not bless.
  *Validate:* `vtest --check lint`.

## CodeRabbit follow-ups of PR #1327 (2026-12-13)
- Windows x64 `wchar_t` (`emit/basic-type.cpp`): the backend type of a wide character is a four-byte `int` on every target; on Windows x64 (16-bit `wchar_t`) a `wchar_t w[2] = {L'A', L'B'}` raw initializer would be four bytes in an eight-byte object.  Map it to a 16-bit unsigned type when it comes back.
- Pointer results of `evaluate_value` (`sema/expression/constant-evaluation.cpp`, `sema.h`): it downgrades pointer results, so its success path for pointers is not reached today; a literal-derived pointer must not be written as an absolute address (`ConstantValue::literal` is ignored) when that changes.

## Windows x64 direct builder (2026-12-14)
The C++ to C lowering is gone, so the direct builder must decline nothing of
vcc's own sources on Windows x64: it now builds all 661 of
`msvc-vxx-sources.txt` (`__int128` by the address of a copy, long double as
double, variadic functions and `va_list` as a `char *`, pointers to data
members as four bytes and to member functions of one word, vector arguments
and results, setjmp with the frame).  Still refused there: a pointer to a
virtual member function, a member function pointer of more than one word
(multiple or virtual inheritance), a data member pointer of a class with
virtual bases, `__float128`/Windows `long double` wider than a double.  The
`msvc` job (link, unit tests, cxx/run) has not run on this yet.

## Narrowing of a bit-field's arithmetic (2026-12-14)
`signed char b{-s.x}; signed char c{~s.x};` with `int x : 8` is a narrowing
error in clang ([dcl.init.list]/7.4: only the bit-field itself is as narrow as
its width); since "a value analysis could not fold is taken not to narrow"
vcc accepts both.  Test: src/test/diag/cxx_narrowing_unary_bit_field.cpp had
them; put them back with the fix.

## Microsoft C++ ABI behind `AbiNames` (2026-12-14)
`AbiNames` (`abi/names/names.cpp`, `sema.h`) is the one place the emitter asks
for a symbol's name; it picks Microsoft's mangler where it has the rule
(functions and variables, `microsoft_symbol_name`) and Itanium's elsewhere.
Each other method is marked "no Microsoft rule" and still returns Itanium's
name on a Microsoft target.  Left: the Microsoft virtual table (`??_7`, with
the complete object locator in slot -1), type descriptors and locators
(`??_R0`..`??_R4`), vbtables (`??_8`; no VTT), thread-safe statics' guards
(`?$TSS0@`, `_Init_thread_epoch`) and vtordisp/`W` thunks: they differ in
structure, not only in name.  Then the rest of the Microsoft exception model:
the throw info and catchable types are emitted (`frontend/cplusplus/emit/ms-exceptions.cpp`),
but `__CxxFrameHandler4` and the `.xdata` unwind and handler tables are not
(`codegen/eh-table.cpp` is Itanium-only).  Each is its own PR, checked against clang's output for
`x86_64-pc-windows-msvc`.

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

- The old analysis (not `-fsema2`) copies a class object by its implicit copy
  constructor as a bitwise copy in constant evaluation, also where a member's
  own copy constructor is user-provided: `struct W { C c; }`, `W y = x;` in a
  constexpr function gives C's values unchanged (run-time code is right).
  Checked for sema2 by `src/test/diag/sema2-constexpr-lambda-bodies.cpp`.

## From CodeRabbit on the combined exceptions PR (#1383)
- C++ constant evaluation: `locate_element_array` gives a recovered array
  pointer extents but no string-literal identity, so `&"x"[0] == &"x"[0]` of two
  tokens folds to false (clang: not constant); and an array-element pointer
  against a member pointer of the same object (`&a[0]` vs `&a[0].i`) falls to
  Unknown.  Validate: `vtest cxx-sema`, clang on both.
- C++ emitter: asm fixed registers over comma alternatives (`"+a,b"` with an
  rbx clobber) choose the last alternative's register; try the alternatives in
  order.  Validate: `vtest vir-x86`.
- x86 `__builtin_ia32_lfence` and `__builtin_ia32_sfence` lower to one full VIR
  fence (`sync_builtin` in `frontend/cplusplus/vir-build/atomic-builtins.cpp`, a
  stronger barrier, so correct); distinct instructions need VIR fence kinds.
  Validate: assembly check in `vtest vir-x86`.
- `__builtin_object_size`: a nested array's flexibility is decided by its own
  declaration, not the enclosing layout (`flexible_member`).  Validate:
  `vtest cxx-run -k object-size`.
- Windows x64 (MSVC): the registers of small vectors of floating lanes, results
  and arguments apart, against clang for `x86_64-pc-windows-msvc`.
- MSVC run harness: a separate test should exit a worker thread to check
  thread-exit destruction.  Validate: the runner's msvc job.
## C++ sema: valid code the unsupported campaign rejects (2026-12-14, #1328)
The campaign took C++11's unsupported declarations from 1532 to 964 and allowed
more rejects while doing it.  Each of these is valid code that clang accepts and
vcc now rejects; each is checked by `vtest cxx-sema` (its row is in
`src/test/cxx/sema/clang-failures.txt`) and should move back to analysed:
- A ref-qualified defaulted assignment beside a user-declared one
  (`X &operator=(const X&) & {..}` with `&& = default`): the defaulted member's
  type keeps no implicit object parameter, so `static_cast<X&&>(a) = b` picks no
  candidate (`class/constructor.cpp`, `class/implicit-assignment.cpp`).  Also
  `X &operator=(const X&) && = default;` accepts an lvalue, and two identical
  ref-qualified defaulted declarations are not diagnosed.
- Two function templates equal by `equivalent_template` but distinct by an
  `enable_if` condition or a lambda in the signature are a redefinition
  (`template/function-template.cpp`, SemaCXX/enable_if.cpp, lambda-unevaluated.cpp).
- A pre-C++17 template template argument with nested packs
  (`template<template<template<class...> class> class TT>` given `template<class> class`),
  `template/template-argument.cpp`.
- An ambiguous type name after `~` in a member access whose lookup finds two
  typedefs (`p->~T()` with `T` in two bases), `expression/destructor-call.cpp`.
- A class template specialization whose definition was refused, measured by
  `sizeof` (`expression/unary-expression.cpp`, reported ill-formed, not unsupported).
- `_BitInt` narrowing in list-initialization ignores the constant's value and a
  bit-field's width (`declaration/initializer.cpp`); an `enable_if` condition
  with `__builtin_LINE()` as default argument is taken as holding.
- `using N::E::a;` of an unscoped enumerator gets the scoped-enumerator warning;
  `gsl::suppress(1)` on a class is ignored without checking its arguments.
- From CodeRabbit's last pass on #1328, each a valid-code edge that now gets an
  error or the wrong overload, to move back to refusals or to analyse properly:
  a block-scope overload that finds an entity of another block
  (`basic/translation-unit.cpp`); `struct alignas(4) S;` after a definition that
  has no `alignas` (`class/class-specifier.cpp`); `T{make()}` with a deleted or
  private copy constructor before C++17 (`declaration/initializer.cpp`); a C-style
  `(B&&)D{}` to a private base (`expression/cast-expression.cpp`); a delete
  operand with a conversion function template (`expression/delete-expression.cpp`);
  the lifetime of `T{7}.*&T::n` bound to a reference
  (`vir-build/calls.cpp` `bound_temporary`); the access of a defaulted copy
  or move constructor passed through `...`, from a nested member or beside a
  private move (`expression/postfix-expression.cpp`); a friend `constexpr K::K(K&)`
  with no such constructor (`class/friend.cpp`); the access of two defaulted
  copy assignments declared with different access (`class/constructor.cpp`);
  an explicit pack followed by a trailing function parameter pack
  (`template/argument-deduction.cpp`); function templates told apart by
  `enable_if` (`template/function-template.cpp`).  Wide bit-fields follow clang's
  aarch64 layout only (a 128-bit container); x86-64 caps it at 64 bits.
Left for design work: the exception-specification diagnostics of a class
specialization (hushed today, clang reports them where needed, with a cycle
check: SemaCXX/libstdcxx_pair_swap_hack.cpp), a shared backing array for an
`initializer_list` with a pointer end, the `__invoke` thunk of a variadic
lambda's function-pointer conversion (generated code is wrong today, so it
stays refused), alias template equivalence, nested-pack deduction.

## macOS self-host build and run (off in src/ci-tests.cmake)
`macos.self-host` and `macos.self-host-run` built vcc with vcc and linked it by
vld, the Mach-O linker (the vccd server they once went through is gone).  Linked by ld64 instead (clang), v++'s objects
fail twice: a weak reference to `_ZTH…` (the initialization function of an
extern thread_local) is undefined, and `vir::opcode_table` (an
`inline constexpr` std::array, `include/vir/opcode-table.h`) is a duplicate
symbol between virtest.cpp.o and codegen/gen/function-builder.cpp.o, so one
of the two is not weak.  `-c` of a small inline constexpr variable is weak
external as it should be, so the cause is in how that table is reached.
Needs a macOS machine.  *Validate:* re-enable the two steps in
src/ci-tests.cmake with ld64 linking, or with a v++ link driver.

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

## enable_if redeclarations (2026-12-16, CodeRabbit on #1430)

- Two member declarations with identical `enable_if` conditions are
  accepted; clang rejects the second ("class member cannot be
  redeclared").  Compare the conditions in `class-specifier.cpp`'s
  redeclaration check.  Validate: the two-line case against clang.

## C++ sema: review follow-ups (CodeRabbit on #1429)

Each found on a small file; validate with `vtest cxx-sema`.

- A constant folded through `reinterpret_cast` in an enumerator or bit-field
  width gives no `gnu-folding-constant` diagnostic, also under `-Werror`.
  Validate with a `vtest diag` case (cxx-sema compares no warnings).
- Two member functions with the same `enable_if` condition are refused as
  unsupported, not diagnosed as a redeclaration.
- `explicit(2)` is accepted: the condition is converted to `bool` before
  narrowing is checked.
- A static data member's lookup claim names the definition of an explicit
  specialization declared before it, not the declaration.
- A null pointer to member or `std::nullptr_t` template argument is not
  checked to be a constant expression (`X<f()>`).
- A compound literal is a prvalue only in an unevaluated operand, so
  `decltype((int){0}) &&r = (int){0};` is refused: make the evaluated one a
  prvalue too (clang's category), keeping file scope's address constants.
- Past 1024 atoms or 4096 split disjunctions two constraints are left
  unordered and the call is ambiguous: refuse as unsupported instead.

- Two function template definitions with one `enable_if` condition that
  differ only in a parameter's name (`x`, `y`) are accepted; clang rejects
  the second (`template/function-template.cpp`,
  `template_parameters_renamed`).  Validate: the two-line case.
- `__func__` in a function's second and later blocks lacks clang's number
  (`f_block_invoke_2`; `sema/expression/lambda-expression.cpp`,
  `block_functions`).  Validate: two blocks in one function against clang
  `-fblocks`.

## C++ sema: dependent noexcept and rebound aliases (2026-12-17, CodeRabbit on #1434)

- A function type keeps no identity for a value-dependent `noexcept(expr)`
  that is not a lone parameter, so `noexcept(!B)` and `noexcept(B && true)`
  declare one template.  Validate: the two declared as overloads stay two, as
  with clang.
- In a member constraint's requires-expression `C::A` is not rebound where the
  unqualified `A` is, so the two can name different types.  Validate:
  `requires { typename Same<A, typename C::A>::yes; }` holds (today its symbol
  does not mangle).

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

- Old analysis: `template <class A = int, class... B> W(A = 0, B...)`: `W x;` is refused.
- Old analysis: an aggregate's empty base with a constructor that does something is refused.
- Old analysis: `M{}` and `new E[2]{}` with an element whose default constructor is explicit are
  accepted (clang refuses them, not `A(1)` from parentheses).  9740c6eec3 has the rule and
  clang's exception for old libraries' containers, whose `#pragma clang system_header` must mark
  only what follows it: `-MM` leaves out what the header includes, not the header.
- Old analysis: `A{.i = 1, .e{}}` with an explicit constructor of `e` is refused.
- Old analysis: `HT h{1}` where HT's only initializer_list constructor is a template is refused.
- All analyses: `IL x{}` calls the list constructor when the default one is a template.
- sema2: `template` is demanded in `(&static_cast<K &>(x))->only<int>()` and
  `static_cast<K &>(x).K::only<int>()`, K a class of no template.
- Old analysis: overriding with another ref-qualifier, or a final destructor, is accepted.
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
