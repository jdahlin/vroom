// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify=cxx11 %s
// Before C++11 a friend function is no member of the class that declares it
// friend (C++03 [class.friend]/2); from C++11 it is the member the class
// declared before it (CWG372), and one it has not declared is an error.
class A {
  void a_member();
  int p;
  friend void A::a_member(); // expected-error {{friends cannot be members of the declaring class}}
};
A a;
class B {
  friend void B::later(); // expected-error {{friends cannot be members of the declaring class}} expected-error {{friend declaration of 'later' does not match any declaration in 'B'}} cxx11-error {{friend declaration of 'later' does not match any declaration in 'B'}}
  void later();
};
