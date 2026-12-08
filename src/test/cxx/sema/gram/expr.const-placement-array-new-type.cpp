// RUN: %clang_cc1 -std=c++2c -fsyntax-only -verify -verify-ignore-unexpected=note %s
// [expr.const]/5.18 (C++26): placement array new whose target storage has a
// different type is not a constant expression.
void *operator new[](__SIZE_TYPE__, void *p) noexcept;

consteval int bad_scalar() {
  int i;
  new (&i) int[1]{1};
  return 0;
}
int a = bad_scalar(); // expected-error {{call to consteval function 'bad_scalar' is not a constant expression}}

consteval int bad_bound() {
  int i[2];
  new (&i) int[1]{1};
  return 0;
}
int b = bad_bound(); // expected-error {{call to consteval function 'bad_bound' is not a constant expression}}
