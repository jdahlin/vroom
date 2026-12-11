// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.copy.assign]/7 (C++03 12.8/12): an implicit copy assignment
// operator whose member's operator= is inaccessible is ill-formed where it
// is defined, at its first use; clang reports it at the class.
class A {
  void operator=(const A &); // expected-note {{implicitly declared private here}}
};
class Test1 { A a; }; // expected-error {{'operator=' is a private member of 'A'}}
void test1() {
  Test1 a;
  a = Test1(); // expected-note {{implicit copy assignment operator for 'Test1' first required here}}
}
