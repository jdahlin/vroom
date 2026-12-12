// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.init]: a class whose definition had errors, initialized from a
// scalar it has no constructor for: what the class lacks is not known,
// and the error follows the class's.
struct A { // expected-note {{candidate function (the implicit copy assignment operator) not viable}}
  A &operator=(int &); // expected-note {{candidate function not viable}}
  static A &operator=(A &, double &); // expected-error {{overloaded 'operator=' cannot be a static member function}}
};
void test(A a, int n, char c) {
  a = n;
  a = c; // expected-error {{no viable overloaded '='}}
}
