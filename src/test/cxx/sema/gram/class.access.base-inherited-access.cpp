// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.access.base]/5-6: a base class, and a public member of it, are
// accessible where an invented public member of the base, or the member,
// named in the derived class is; [class.protected]/1 then wants an object
// of the accessing class.
struct B { int i; }; // expected-note 3 {{member is declared here}}
struct D : private B { // expected-note {{constrained by private inheritance here}}
  struct N { void f(D *d) { B *b = d; (void)b; } };
};
struct I : protected B {}; // expected-note 2 {{constrained by protected inheritance here}}
struct Q : I {
  void f(I *ip) {
    ip->i = 0; // expected-error {{'i' is a protected member of 'B'}}
    B *bp = ip;
    bp->i = 5;
  }
  void g(Q *q) { q->i = 1; B *b = this; (void)b; }
};
void h(D *d) { d->i = 0; } // expected-error {{'i' is a private member of 'B'}}
void k(I *ip) { ip->i = 0; } // expected-error {{'i' is a protected member of 'B'}}
struct R : D { void f(D *d) { ::B *b = d; } }; // expected-error {{cannot cast 'D' to its private base class '::B'}} expected-note@7 {{declared private here}}
