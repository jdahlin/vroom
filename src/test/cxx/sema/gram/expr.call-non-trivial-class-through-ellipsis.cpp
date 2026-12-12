// RUN: %clang_cc1 -std=c++11 -fsyntax-only -Wno-error=non-pod-varargs -verify %s
// [expr.call]/12: a class with a non-trivial destructor passed through the
// ellipsis is conditionally-supported; clang's call aborts at run time.
struct Base { virtual ~Base(); };
int eat(...);
void f(Base &b) {
  eat(b); // expected-warning {{cannot pass object of non-trivial type 'Base' through variadic function; call will abort at runtime}}
}
int n = sizeof(eat(*(Base *)0));
