// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -fsyntax-only -verify %s
// [expr.prim.lambda.capture]/3: a lambda-expression in a default argument
// has the parameter scope as its innermost enclosing scope, no block
// scope, so it has no capture-default.
struct S {
  int n;
  int g(int k = ([=] { return n; }(), 0)); // expected-error {{non-local lambda expression cannot have a capture-default}} expected-error {{invalid use of non-static data member}}
  int h(int k = ([&] { return n; }(), 0)); // expected-error {{non-local lambda expression cannot have a capture-default}} expected-error {{invalid use of non-static data member}}
  int i(int k = ([] { return 0; }(), 0));
};
int a[2];
int f(int *p = &a[1]);
