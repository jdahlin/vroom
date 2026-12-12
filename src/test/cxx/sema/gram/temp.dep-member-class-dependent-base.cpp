// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.dep]/3, [temp.dep.type]: in a member class of a class template, a
// base that is another member class of the template is a dependent base,
// whose scope unqualified lookup does not examine: f() names A's member,
// which is no member of F.
template <typename T> struct A {
  int f();
  struct E { char &f(); };
  struct F : E {
    char &g() { return f(); } // expected-error {{'A<int>::f' is not a member of class 'A<int>::F'}}
  };
};
char &r = A<int>::F().g(); // expected-note {{in instantiation of}}
