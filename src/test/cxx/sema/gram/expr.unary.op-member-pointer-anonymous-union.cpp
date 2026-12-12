// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.unary.op]/3.1, [class.union.anon]/1: &C::m of a variant member of
// an anonymous union in C is a pointer to member of C, also as a
// template argument ([temp.arg.nontype]/1: written as &C::m).
// expected-no-diagnostics
struct Z {
  int int_member;
  union {
    int union_member;
    float other;
  };
};
template <int Z::*pm> struct A7c;
A7c<&Z::union_member> *a18_5;
int Z::*p = &Z::union_member;
int read(Z &z) { return z.*p; }
