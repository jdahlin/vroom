// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.type.conv], [class.copy.ctor]/6: T(x) of a class without
// user-declared constructors has its implicit copy constructor only: an
// argument that is no T, of no class derived from T and without
// conversion functions, initializes nothing.
namespace A { struct S {}; }
struct f {}; // expected-note 3+ {{candidate constructor}}
struct g { int x; }; // expected-note 2+ {{candidate constructor}}
struct d : f {};
struct c { operator f() const; };
enum E { e };
void t(A::S as) { (void) f(as); } // expected-error {{no matching conversion for functional-style cast from 'A::S' to 'f'}}
void u() { (void) g(1); } // expected-error {{no matching conversion for functional-style cast from 'int' to 'g'}}
void v() { (void) f(e); } // expected-error {{no matching conversion for functional-style cast from 'E' to 'f'}}
void w(d x, c y) { (void) f(x); (void) f(y); }
