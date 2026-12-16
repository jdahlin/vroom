# Upstream compiler bugs found

Crashes (and other bugs worth reporting) of clang and GCC met while testing
vcc against them, kept here until there is time to report them.  None is
reported upstream yet; when one is, add its link (llvm/llvm-project issue,
gcc.gnu.org bugzilla) to its entry.  Add one with the smallest input that
shows it, the exact version and command, and how it affects a harness.

# Clang

## 1. SemaCXX/using-decl-templates.cpp: segmentation fault

Noted in `src/scripts/cxx-sema.py` (`check`): the harness compares only up to the
place clang crashed.  Not re-checked or reduced here.

## 2. Recursive noexcept specification: stack overflow, segmentation fault

Found 2026-11-25, clang 23.1.6 (Ubuntu, 23.1.6 ++20261116013916),
x86-64, `ulimit -s` 8192:

```c++
template <typename T> struct S {
    S() noexcept(noexcept(S<S>()));
};
S<void> t;
```

`clang++ -std=c++11 -fsyntax-only` warns "stack nearly exhausted" and dies
with SIGSEGV (3 of 3 runs) instead of reporting the instantiation depth, as
it does with a small `-ftemplate-depth`.  g++ reports the depth.

In the suite this is `SemaTemplate/instantiation-depth.cpp -std=c++11
-DNOEXCEPT` (the harness does not pass the test's `-ftemplate-depth=5`).
Where clang crashes, line 21 on is not compared; where it does not (the
premerge run of 2026-11-25 on jdahlin/vroom#594), `cxx-sema.py --check`
failed with a new "we accept" at `instantiation-depth.cpp:21`: vcc accepted
the program, which the crash hid.  vcc now refuses this self-growing shape
([temp.inst]/15's deferred specifications are still not instantiated).

## Related: warning analysis

`src/scripts/cxx-sema.py` also notes that clang 23's `-Wthread-safety` crashes on
SemaCXX/warn-thread-safety-analysis.cpp; the harness retries without the
`-W` options.  Not re-checked here.

# GCC

## G1. Enumeration defined through a namespace alias: segmentation fault

Found 2026-11-30, g++-15 (Ubuntu 15.2.0-16ubuntu1) 15.2.0, x86-64:

```c++
namespace q { enum class E; }
namespace a = q;
enum class a::E {};
```

`g++-15 -std=c++20 -fsyntax-only` reports "internal compiler error:
Segmentation fault" at the enum-specifier.  An unscoped enumeration with a
fixed underlying type (`enum E : int;` ... `enum a::E : int {};`) crashes
the same way; `enum class q::E {};` (no alias) and a class
(`struct a::X {};`) do not.  The program is well-formed ([dcl.enum]/4:
the alias refers to q, where E was declared); clang accepts it.

Met in clang's SemaCXX/inline-namespace-redeclarations.cpp:32, while
checking vcc's [dcl.enum]/4 against a second compiler
(doc/audit/dcl.enum.md).  No harness runs GCC on it.

