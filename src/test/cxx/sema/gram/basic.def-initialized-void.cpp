// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.def]/2, /5: a declaration with an initializer is a definition, and
// a defined object's type is complete: void is not.
void a = 1;        // expected-error {{variable has incomplete type 'void'}}
void b(2);         // expected-error {{variable has incomplete type 'void'}}
extern void c = 3; // expected-error {{variable has incomplete type 'void'}}
void f() {
  void d = 4; // expected-error {{variable has incomplete type 'void'}}
}
