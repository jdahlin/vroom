// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [conv.mem]/2, [conv.qual] (CWG794): no standard conversion changes a
// pointer to member's class and member type at once.
struct B {};
struct D : B {};
struct X {
  D d;
  const int i;
};
struct Y : X {};
B Y::*pm = &X::d; // expected-error {{cannot initialize a variable of type 'B Y::*' with an rvalue of type 'D X::*': different classes ('Y' vs 'X')}}
const int Y::*pi = &X::i;
