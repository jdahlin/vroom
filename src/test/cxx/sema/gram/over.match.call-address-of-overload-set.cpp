// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.match.call]/1: the address of an overload set called; a class's
// non-static member functions are no candidates.
char &f(char);
int &f(int);
int &a = (&f)(0);
char &b = (&f)('0');
struct A {
  char &m(char);
  static int &m(int);
  void g() {
    int &c = (&A::m)(0);
    char &d = (&A::m)('0'); // expected-error {{non-const lvalue reference to type 'char' cannot bind to a value of unrelated type 'int'}}
  }
};
struct B {
  void n(int);
  void n(char);
  void g() {
    (&B::n)(0); // expected-error {{no matching function for call to 'n'}}
  }
};
