// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [except.spec]/1 (C++14), [temp.variadic]/5: type-id ... in a
// dynamic-exception-specification is one type for each element of the
// pack (clang accepts variadic templates in C++98, a warning); a single
// T... is no throw(...).  [except.spec]/5: an overrider allows only what
// the expanded specification allows.
#pragma clang diagnostic ignored "-Wc++11-extensions"
template <typename... T> struct B {
  virtual void f() throw(T...); // expected-note 2 {{overridden virtual function is here}}
  virtual void g() throw(T..., long);
};
struct D : B<int, float> {
  void f() throw(int, float);
  void g() throw(long, float);
};
struct E : B<int> {
  void f() throw(int, double); // expected-error {{exception specification of overriding function is more lax than base version}}
};
struct F : B<> {
  void f() throw(int); // expected-error {{exception specification of overriding function is more lax than base version}}
};
template <typename... T> void h() throw(T *...);
void use() { h<int, char>(); }
