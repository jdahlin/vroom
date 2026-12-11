// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.temporary]/1 (C++03): copy-initialization from another type makes
// a temporary that is then copied, and the copy constructor shall be
// accessible even when the copy is elided.
class A {
public:
  A(const char *);
private:
  A(const A &); // expected-note 3 {{declared private here}}
};
A f() { return "x"; } // expected-error {{calling a private constructor}}
void g() { A a = "y"; } // expected-error {{calling a private constructor}}
void k(A);
void m() { k("z"); } // expected-error {{calling a private constructor}}
void n() { A a("w"); }
