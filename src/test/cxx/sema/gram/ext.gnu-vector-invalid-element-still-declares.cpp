// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// A rejected vector_size leaves the type as declared: uses are judged on
// their own.
typedef int myvect[4] __attribute__((vector_size(16))); // expected-error {{invalid vector element type}}
void foo(myvect *in, myvect *out) { (*out)[0] = (*in)[0]; }
