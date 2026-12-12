// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.spec.auto]/3: a placeholder parameter type belongs to a function
// declaration (or a lambda): not to the function type of a pointer or a
// typedef (CWG625); a template declares no typedef-name ([temp.pre]).
#pragma clang diagnostic ignored "-Wc++11-extensions"
#pragma clang diagnostic ignored "-Wc++20-extensions"
void f(int);
void (*p)(auto) = f; // expected-error {{'auto' not allowed in function prototype that is not a function declaration}}
typedef void t(auto); // expected-error {{'auto' not allowed in function prototype that is not a function declaration}}
void h(void (*q)(auto)); // expected-error {{'auto' not allowed in function prototype that is not a function declaration}}
void k() { void (*r)(auto); } // expected-error {{'auto' not allowed in function prototype that is not a function declaration}}
template <class T> typedef void tt(T); // expected-error {{a typedef cannot be a template}}
