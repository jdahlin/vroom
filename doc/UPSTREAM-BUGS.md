# Upstream compiler bugs found

Crashes (and other bugs worth reporting) of clang and GCC met while testing
vcc against them, kept here until there is time to report them.  None is
reported upstream yet; when one is, add its link (llvm/llvm-project issue,
gcc.gnu.org bugzilla) to its entry.  Add one with the smallest input that
shows it, the exact version and command, and how it affects a harness.

# Clang

## 1. SemaCXX/using-decl-templates.cpp: segmentation fault

Noted in `vtest cxx-sema` (`check`): the harness compares only up to the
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
premerge run of 2026-11-25 on jdahlin/vroom#594), `vtest cxx-sema --check`
failed with a new "we accept" at `instantiation-depth.cpp:21`: vcc accepted
the program, which the crash hid.  vcc now refuses this self-growing shape
([temp.inst]/15's deferred specifications are still not instantiated).

## 3. asm goto with outputs: a spilled output is stored on the fall-through only

Found 2026-12-25, clang 23.1.6, x86-64, `-O1` to `-O3` (`-O0` is right, as is GCC).  An
output of an `asm goto` that the register allocator spills is stored to its slot behind the
asm where it falls through; the blocks at the labels reload the slot, which nothing wrote on
their way (`addl %r13d, 4(%rsp)` at the label, with the value of before the asm in it).
Reproducer: `src/test/cxx/run/asm-goto-outputs-on-every-way.cpp`, which exits 2.

## 4. Microsoft's ABI: the guard of a static local after a constant-initialized one

Found 2026-12-25, clang 23.1.6 against cl 19.52, `--target=x86_64-pc-windows-msvc`:

```c++
int f();
inline int g() { static int a = 5; static int b = f(); return a + b; }
int h() { return g(); }
```

clang names the guard of `b` `?$TSS1@?1??g@@YAHXZ@4HA`, cl `?$TSS0@...`: clang numbers every
static local variable (`getStaticLocalNumber`), cl those that have a guard.  Linked together at
`-O2`, where each unit has `g` inline, `b` is initialized twice.  v++ has clang's names.

## 5. Microsoft's ABI: three class layouts that are not cl's

Found 2026-12-25, clang 23.1.6 against cl 19.52, `--target=x86_64-pc-windows-msvc`: `#pragma pack` and a member whose class has
a small `__declspec(align)`, `[[msvc::no_unique_address]]` in a class with bases, `__declspec(empty_bases)` with a vfptr base and
a virtual one.  The table with each result is in SPEC-msvc-layout.md.  v++ has cl's.  The first:

```c++
struct __declspec(align(2)) S { int x; };
#pragma pack(push, 2)
struct T { char c; S s; };   // cl: size 6, align 2, s at 2; clang: 8, 4, 4
```

## 6. clang-tidy: a custom check of the file before reads freed options

Found 2026-12-29 by clang-tidy 23.1.7 built with v++, where
`clang-tidy/infrastructure/custom-query-check.cpp` crashed.  With
`--experimental-custom-checks`, `custom::registerCustomChecks` returns for a file
without custom checks before it takes the last file's away; their factories
keep a reference to options that `ClangTidyContext::setCurrentFile` has freed.
valgrind reports the same read in Debian's clang-tidy-23, whose freed memory
happens to be intact.  `packages/ports/llvm-tests` has the fix as a patch.

## Related: warning analysis

`vtest cxx-sema` also notes that clang 23's `-Wthread-safety` crashes on
SemaCXX/warn-thread-safety-analysis.cpp; the harness retries without the
`-W` options.  Not re-checked here.

## 6. Windows on arm64: a variadic call does not split a structure between x7 and the stack

Found 2026-12-29, clang 23.1.7, `--target=aarch64-pc-windows-msvc`:

```c
typedef struct { long long a, b; } P;
int last(int n, ...);
int call(P p) { return last(0, 1, 2, 3, 4, 5, 6, p); }
```

The caller leaves x7 unset and stores all of `p` on the stack.  Microsoft's "Overview of ARM64 ABI conventions" allocates a
variadic function's arguments "to an imaginary stack, where the first 64 bytes of the stack are loaded into x0-x7", so `p.a`
is in x7 and `p.b` at the stack's start.  clang's own `va_arg` reads it from there, and so gets a wrong value from clang's
caller.  v++ follows Microsoft on both sides.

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

# MSVC

## M1. A view of an 8-byte by-value argument indexes with all 64 bits

Found 2026-12-21, cl 19.52.37032 for x64 (`/O2`, vcc's Windows host build),
under Wine and on the CI's windows2025 runner.  `SyntaxElement` is 8 bytes,
a node index and a child word, passed by value in one register.
`InitializationRules::initialize(Type, SyntaxElement written)` made the
4-byte view `Initializer(written)` (the node index alone) and called
`visit` on it.  After the view's inlined kind check, the code indexed the
syntax tree's nodes with `lea (%r9,%r9,4)` on the whole 64-bit register, as
if it held the zero-extended index.  Its high half is the child word, so
for every node the address is non-canonical and the read faults (Wine
reports `FFFFFFFFFFFFFFFF`, vtest "signal 5": exit 0xC0000005).  On the
path where the check fails, the compiler zeroes the register with
`xor %r9d, %r9d`; it seems to assume the same of the other path.

Making the view in a local first faults the same way.  Taking `written` as
`const SyntaxElement &` loads the index with a 32-bit `mov`, and the fault
goes away.  No standalone reproducer yet; the instance is vcc's tree at
`7bd2a8333f`, with `initialize` taking `written` by value.  Every `-fsema2`
compile with an initializer crashes the MSVC-built `v++`; clang's and GCC's
builds are correct.

## M2. The table entry a covariant override adds passes a wrong `this` during construction

Found 2026-12-25, cl 19.52.37032 for x64, at every level.  A covariant override of a virtual base's function gets an entry of
its own after the inherited ones.  The inherited entry adjusts `this` by the vtordisp, the added one does not
(`?self@M@@UEAAPEAU1@XZ`, not `?self@M@@$4PPPPPPPM@A@EAAPEAU1@XZ`), so a call through it while a more derived object is being
made has a wrong `this`:

```cpp
extern "C" int printf(const char *, ...);
struct A { virtual A *self() { return this; } int a = 1; };
struct M : virtual A { M(); M *self() override { printf("%d", m); return this; } int m = 2; };
struct Pad { long long pad[4] = {7, 7, 7, 7}; };
struct Z : M, Pad {};
void through(M *m) { printf(" %s\n", m->self() == m ? "same" : "wrong this"); }
M::M() { through(this); }
int main() { Z z; }
```

cl prints garbage and "wrong this", clang and v++ "2 same".  v++ keeps the adjusting entry: with a complete object both do the
same, and either compiler's table works with the other's calls.
