// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.member.lookup]/3, /6 (cwg306): type declarations found in
// several bases are replaced by the types they designate; one type is no
// ambiguity, different types (cv-qualifiers too) are.
struct A { struct B {}; };
struct C { typedef A::B B; };
struct D : A, A::B, C {};
D::B b;
struct X {}; // expected-note {{member type 'X' found by ambiguous name lookup}}
template <typename T> struct Y { typedef T X; }; // expected-note {{member type 'const X' found by ambiguous name lookup}}
template <typename T> struct Z : X, Y<T> {};
Z<X>::X zx;
Z<const X>::X zcx; // expected-error {{member 'X' found in multiple base classes of different types}}
struct P { typedef int T; }; // expected-note {{member type 'int' found by ambiguous name lookup}}
struct Q { typedef long T; }; // expected-note {{member type 'long' found by ambiguous name lookup}}
struct R : P, Q {};
R::T r; // expected-error {{member 'T' found in multiple base classes of different types}}
