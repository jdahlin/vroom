// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:clang_atomic] _Atomic after a member function's parameters is no
// cv-qualifier: an error at the class (template's definition), the
// function declared without it; the template's specializations are fine.
template <typename T> struct atomic {
  T value;
  void f() _Atomic; // expected-error {{expected ';' at end of declaration list}}
};
template <typename T> struct user {
  struct inner { char n[sizeof(T)]; };
  atomic<inner> i;
};
user<int> u;
atomic<int> v;
int k = sizeof(v);
struct S {
  void f() _Atomic; // expected-error {{expected ';' at end of declaration list}}
  int x;
};
void g(S s) { s.f(); }
