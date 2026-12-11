// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [class.member.lookup]/6 (CWG306, CWG39): a class, its
// injected-class-name and a typedef-name of it found in different bases
// denote one type; the lookup is not ambiguous.
struct A { struct B {}; };
struct C { typedef A::B B; };
struct D : A, A::B, C {};
D::B b;
struct E : A, C {};
E::B e;
