// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.lookup.qual], [basic.lookup.unqual]: a declaration that was not
// parsed may declare a name only in its own namespace and the ones it
// encloses: a name another namespace lacks is undeclared.
namespace N {
  int g(int) +; // expected-error {{expected function body after function declarator}}
  struct T;
}
namespace M {
  struct S {};
  int v = g; // expected-error {{use of undeclared identifier 'g'}}
}
M::g w; // expected-error {{no type named 'g' in namespace 'M'}}
