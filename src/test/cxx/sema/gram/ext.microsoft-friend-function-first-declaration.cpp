// RUN: %clang_cc1 -std=c++98 -fms-compatibility -fsyntax-only -verify %s
// [class.friend]/4 with clang's Microsoft compatibility: a friend
// function whose name no enclosing scope declares is first declared in
// the innermost enclosing namespace, found by argument-dependent lookup
// only, as without it.
struct X {
  friend int operator,(X, X);
  friend void g(X);
  friend void k();
};
void use(X x) {
  (void)(x, x);
  g(x);
  k(); // expected-error {{use of undeclared identifier 'k'}}
}
