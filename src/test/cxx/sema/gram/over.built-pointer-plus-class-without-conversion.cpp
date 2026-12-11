// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.built]/14, [expr.add]/1: a class with no conversion function is no
// integral offset for a pointer, so no built-in + takes it.
struct X {};
void f(int);
int *p;
void g() {
  (void)(X() + p); // expected-error {{invalid operands to binary expression ('X' and 'int *')}}
  (void)(&f + X()); // expected-error {{invalid operands to binary expression ('void (*)(int)' and 'X')}}
}
