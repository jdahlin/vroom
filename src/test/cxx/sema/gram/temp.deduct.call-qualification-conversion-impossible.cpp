// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.deduct.call]/4.2: the transformed A may be converted to the deduced
// A by a qualification conversion only; adding volatile below a level that
// is not const is none ([conv.qual]/3), so deduction fails.
struct S {};
template <typename T> void b2a(volatile T *S::*const *); // expected-note {{candidate template ignored: deduced type 'volatile int *S::*const *' of 1st parameter does not match adjusted type 'int *S::**' of argument [with T = int]}}
template <typename T> void b2(volatile T *const S::*const *);
void test() {
  int *S::*am[3];
  b2(am);
  b2a(am); // expected-error {{no matching function for call to 'b2a'}}
}
