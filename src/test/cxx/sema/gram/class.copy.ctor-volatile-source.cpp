// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.copy.ctor]/7, [dcl.init.ref]/5 (cwg535): the implicit
// X(const X &) binds no volatile glvalue, so a class whose implicit copy
// constructor could not be defined is initialized from a volatile object by
// a user-declared constructor, and without one none is viable.
class X { X(const X &); public: X(); };
struct A { X x; A(); template <typename T> A(T &); };
struct B : A { X y; B(); B(volatile A &); };
extern volatile B b1;
B b2(b1);
struct C { X x; C(); }; // expected-note 2 {{candidate constructor}}
extern volatile C c1;
C c2(c1); // expected-error {{no matching constructor for initialization of 'C'}}
struct D { X x; D(); D(const volatile D &); };
extern volatile D d1;
D d2(d1);
