// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A class that is ill-formed only because a member follows another
// declaration's error holds its name with that cause: a use of the class
// follows the error too, not a refusal.
typedef int A[-1]; // expected-error {{array with a negative size}}
struct X {
  A m;
  int n;
};
void use(X &x) { x.q = 0; } // expected-error {{no member named 'q' in 'X'}}
