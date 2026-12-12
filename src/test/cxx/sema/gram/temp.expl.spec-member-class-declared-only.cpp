// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.expl.spec]/17: a member class explicitly specialized and only
// declared is incomplete for that specialization: the template's
// definition (whose base double is no class) is not instantiated.
template <typename T> struct X0 {
  struct Inner : public T {};
};
template <> struct X0<double>::Inner; // expected-note {{forward declaration}}
template <> struct X0<float>::Inner;
template <> struct X0<float>::Inner { int f; };
X0<float>::Inner a;
X0<double>::Inner b; // expected-error {{incomplete type}}
X0<double>::Inner *c;
