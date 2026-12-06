// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// [dcl.spec.auto]/6: a placeholder type where none may appear, and
// [dcl.fct]/22: abbreviated function templates declared without a body.
template <class T> concept C = sizeof(T) >= 4;
template <class T> struct U {};
int n;
void casts() {
  (void)static_cast<auto>(n);  // expected-error{{'auto' not allowed here}}
  (void)(auto)(n);             // expected-error{{'auto' not allowed here}}
  (void)sizeof(auto);          // expected-error{{'auto' not allowed here}}
  U<auto> v;                   // expected-error{{'auto' not allowed in template argument}}
}
enum E : auto {};              // expected-error{{'auto' not allowed here}}
using A = auto;                // expected-error{{'auto' not allowed in type alias}}
using F = auto (*)() -> int;

int f1(C auto x);
int f0(auto x, auto y);
struct S {
  int v;
  S(C auto a);
  int m(auto b);
  int k(C auto c) const;
};
int f1(C auto x) { return x; }
int f0(auto x, auto y) { return x + int(y); }
S::S(C auto a) : v(a) {}
int S::m(auto b) { return v + b; }
int S::k(C auto c) const { return v + c; }
int use() {
  S s(5);
  return f1(3) + f0(1, 2.0) + s.m(4) + s.k(7);
}
