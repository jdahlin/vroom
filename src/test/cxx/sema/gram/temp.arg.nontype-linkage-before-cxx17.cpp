// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.arg.nontype]/1 (C++14): an address argument names an object or
// function with linkage (C++17 dropped it); one with internal linkage is
// clang's C++11 extension in C++98.  [temp.param]/10: a parameter of
// function or array type T, T a type parameter, is adjusted to a pointer.
#pragma clang diagnostic ignored "-Wc++11-extensions"
#pragma clang diagnostic ignored "-Wlocal-type-template-args"
template <void (*F)()> void p() {}
template <typename T, T F> void a() {}
template <class T> void q() {}
template <int *I> void i() {}
void f() {}
static void s() {}
int y[3];
void use() {
  p<f>();
  p<s>();
  a<void(), f>();
  a<int[3], y>();
  struct L { static void m() {} };
  p<L::m>(); // expected-error {{no matching function for call to 'p'}}
             // expected-note@8 {{does not have linkage}}
  p<q<L> >(); // expected-error {{no matching function for call to 'p'}}
              // expected-note@8 {{does not have linkage}}
  a<void(), L::m>(); // expected-error {{no matching function for call to 'a'}}
                     // expected-note@9 {{candidate template ignored}}
  static int v;
  i<&v>(); // expected-error {{no matching function for call to 'i'}}
           // expected-note@11 {{does not have linkage}}
}
