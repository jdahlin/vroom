// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// [over.match.ctor], [over.best.ics]/4 before C++17: in a
// direct-initialization from a class with a conversion function to the
// target, a converting constructor taking the argument by a standard
// conversion beats the copy through the conversion function (cwg243), and
// one taking it through another conversion function ties with it.
struct B;
struct A { A(B); A(); };
struct B { operator A(); } b;
A a1(b);
struct C;
struct D { D(const C &); D(); };
struct C { operator D(); } c;
D d1(c);
struct E;
struct F { F(int); F(); }; // expected-note 1+ {{candidate constructor}}
struct E { operator F(); operator int(); } e;
F f1(e); // expected-error {{call to constructor of 'F' is ambiguous}}
