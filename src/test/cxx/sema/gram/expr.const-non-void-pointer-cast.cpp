// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify -verify-ignore-unexpected=note %s
constexpr float *cast_ptr(int *p) { return reinterpret_cast<float *>(p); } // expected-error {{never produces a constant expression}}
int x = 0;
constexpr float *fp = cast_ptr(&x); // expected-error {{must be initialized by a constant expression}}
