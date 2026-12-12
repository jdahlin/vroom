// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.deduct]/2, /11, [over.match.viable] (cwg577): with every template
// parameter given explicitly and no pack, nothing is left to deduce; a
// substitution that fails, or a call the specialization cannot take,
// leaves the only candidate not viable.
template <typename T> void i(T); // expected-note 2 {{candidate function template not viable: requires 1 argument, but 0 were provided}}
template <typename T, typename U> int n(T, U); // expected-note {{candidate function template not viable: requires 2 arguments, but 1 was provided}}
void k() {
  i<void>(); // expected-error {{no matching function for call to 'i'}}
  i<const void>(); // expected-error {{no matching function for call to 'i'}}
  i<int>(1);
  n<int, int>(1); // expected-error {{no matching function for call to 'n'}}
}
