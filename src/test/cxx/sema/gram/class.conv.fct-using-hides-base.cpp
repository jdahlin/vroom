// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.conv.fct]/4, [namespace.udecl]/1, [class.member.lookup]: a
// using-declaration naming a base's conversion function declares it in the
// class, hiding another base's conversion function to the same type; two
// bases' conversion functions to one type, neither hidden, are ambiguous
// ([over.match.conv], [over.match.best]).
struct Base2 { operator int(); }; // expected-note {{candidate function}}
struct Base3 { operator int(); }; // expected-note {{candidate function}}
struct Derived23 : Base2, Base3 { using Base2::operator int; };
struct ExtraDerived23 : Derived23 {};
void test3(ExtraDerived23 ed) { int i = ed; }
void test4(Derived23 d) { int i = d; }
struct N : Base2, Base3 {};
void test5(N n) { int i = n; } // expected-error {{conversion from 'N' to 'int' is ambiguous}}
struct M : Base2, Base3 { operator int(); };
void test6(M m) { int i = m; }
