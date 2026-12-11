// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.best.ics]/4 (CWG84): before C++17 the conversion function's B
// prvalue is copied by a constructor whose argument takes no user-defined
// conversion: B(B&) does not bind it, and B(C) would need operator C.
struct B;
struct A { operator B() const; };
struct C {};
struct B {
  B(B &); // expected-note {{candidate constructor not viable: expects an lvalue for 1st argument}}
  B(C); // expected-note {{candidate constructor not viable: no known conversion from 'B' to 'C' for 1st argument}}
  operator C() const;
};
A a;
B b = a; // expected-error {{no viable constructor copying variable of type 'B'}}
