// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// [basic.stc.dynamic.allocation]/1: an allocation function whose first
// parameter is not std::size_t is an error clang recovers from; it is
// still a declaration the new-expression's lookup has analysed, which
// then finds no viable function.
struct Bad {
  void *operator new(signed char); // expected-error {{'operator new' takes type size_t ('unsigned long') as 1st parameter}}
};
void f() {
  new (1, 2) int; // expected-error {{no matching function for call to 'operator new'}}
  // expected-note@*:* {{requires 2 arguments, but 3 were provided}}
  // expected-note@*:* {{requires 1 argument, but 3 were provided}}
}
