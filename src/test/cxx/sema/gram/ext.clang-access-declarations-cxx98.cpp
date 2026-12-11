// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// C++03's access declaration: S::n; in a class is using S::n;, deprecated.
struct S { int n; void operator+(int); int f(); };
struct T : private S {
  S::n; // expected-warning {{access declarations are deprecated}}
  S::operator+; // expected-warning {{access declarations are deprecated}}
  S::f; // expected-warning {{access declarations are deprecated}}
};
int g(T t) { t + 1; return t.n + t.f(); }
namespace N { int m; }
struct U : S {
  N::m; // expected-warning {{access declarations are deprecated}} expected-error {{not a class}}
};
