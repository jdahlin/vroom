// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.abstract]/3 (P0929R2, which clang applies to every edition): a
// function declaration that is no definition may have parameters and a
// return type of abstract class type; a definition, a call passing one,
// and an object of one may not.
struct Abs { virtual void x() = 0; int v; }; // expected-note 0+ {{unimplemented pure virtual method}}
void f(Abs);
Abs h();
struct S { S(Abs); Abs g(Abs); };
template <class T> struct C { C(T); typedef int type; };
C<Abs>::type n;
void baz(Abs &);
template <class T> typename C<T>::type baz(T);
void call(Abs *a) { baz(*a); }
int use() { return h().v; }
void pass(Abs &a) { f(a); } // expected-error {{allocating an object of abstract class type 'Abs'}}
void def(Abs) {} // expected-error {{parameter type 'Abs' is an abstract class}}
void obj() { Abs x = h(); } // expected-error {{variable type 'Abs' is an abstract class}}

// A rejected definition still declares its function: a later declaration of
// the name is judged on its own.
void g(Abs) {} // expected-error {{parameter type 'Abs' is an abstract class}}
void g(int);
void k(Abs[1]) {} // expected-error {{abstract class}}
void k(int);
Abs r(int) { throw 0; } // expected-error {{return type 'Abs' is an abstract class}}
void r(char);
