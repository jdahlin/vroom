// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.dtor]: before C++11 D's implicit virtual destructor, which finds
// no usual operator delete, is ill-formed where it is first used, in f:
// not in Holder, whose implicit members nothing uses.
struct B { virtual ~B(); };
struct D : B { // expected-error {{no suitable member 'operator delete' in 'D'}}
  void operator delete(void *, int); // expected-note {{member 'operator delete' declared here}}
};
struct Holder { D d; };
void f() { D d; } // expected-note {{in implicit destructor for 'D' first required here}}
