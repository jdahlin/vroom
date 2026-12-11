// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [impl.clang] a member-declaration in error is an invalid member of a
// class clang completes and goes on with.
struct A {
  A &operator+=(int &);
  static A &operator+=(A &, double &); // expected-error {{overloaded 'operator+=' cannot be a static member function}}
  int x;
};
int f(A &a, int &i) { a += i; return a.x; }
