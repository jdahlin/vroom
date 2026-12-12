// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.lookup.unqual], [basic.lookup.argdep]: a declaration that was not
// parsed may declare a called name only where the call's lookup looks:
// one in an unrelated namespace leaves the name undeclared.
namespace N {
  int g(int) +; // expected-error {{expected function body after function declarator}}
}
namespace M {
  struct X {};
  void h(X x) {
    g(1); // expected-error {{use of undeclared identifier 'g'}}
    g(x); // expected-error {{use of undeclared identifier 'g'}}
  }
}
