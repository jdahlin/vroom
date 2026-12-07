// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify -Wno-mismatched-new-delete %s
// [expr.new]/10, [expr.delete]/9, [expr.const]/5.18: C++20 array new and
// array delete in constant expressions.

constexpr int sum(int n)
{
    int *p = new int[n];
    for (int i = 0; i < n; ++i)
        p[i] = i;
    int k = 0;
    for (int i = 0; i < n; ++i)
        k += p[i];
    delete[] p;
    return k;
}
static_assert(sum(10) == 45);

static_assert((delete[] (new int[3] + 1), true)); // expected-error {{static assertion expression is not an integral constant expression}} expected-note {{delete of pointer to subobject}}

struct S { int v = 7; constexpr ~S() {} };
constexpr int classes() { S *p = new S[3]; int r = p[2].v; delete[] p; return r; }
static_assert(classes() == 7);

constexpr bool empty() { int *p = new int[0]; delete[] p; return true; }
static_assert(empty());

constexpr bool scalar_delete() { int *p = new int[2]; delete p; return true; } // expected-error {{constexpr function never produces a constant expression}} expected-note 0+ {{}}
static_assert(scalar_delete()); // expected-error {{static assertion expression is not an integral constant expression}} expected-note 0+ {{}}

constexpr bool array_delete() { int *p = new int; delete[] p; return true; } // expected-error {{constexpr function never produces a constant expression}} expected-note 0+ {{}}
static_assert(array_delete()); // expected-error {{static assertion expression is not an integral constant expression}} expected-note 0+ {{}}

constexpr bool leak() { int *p = new int[2]; return true; } // expected-note {{}}
static_assert(leak()); // expected-error {{static assertion expression is not an integral constant expression}} expected-note 0+ {{}}

constexpr bool twice() { int *p = new int[2]; delete[] p; delete[] p; return true; } // expected-error {{constexpr function never produces a constant expression}} expected-note 0+ {{}}
static_assert(twice()); // expected-error {{static assertion expression is not an integral constant expression}} expected-note 0+ {{}}
