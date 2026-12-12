// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.rel]/2: no relational comparison of pointers to members.
// [expr.type], [conv.qual]/3 (cwg1512): the composite pointer type of
// pointers to members of several levels is their cv-combined type, the
// derived class at each level; with unrelated classes there is none.
struct A {};
struct B : A {};
struct C {};
template <typename T> T val();
bool lt(int A::*p, int A::*q) { return p < q; } // expected-error {{invalid operands to binary expression ('int A::*' and 'int A::*')}}
bool composite(const int *A::*x, volatile int *B::*y) { return x == y; }
template <typename P, typename Q>
char no_composite(__typeof(val<P>() == val<Q>()) * = 0);
template <typename P, typename Q> int no_composite(int = 0);
typedef char unrelated_functions[sizeof(no_composite<int (A::*)(), int (C::*)()>()) - 3];
template <typename P, typename Q>
char has_composite(__typeof(val<P>() == val<Q>()) *);
typedef char related[sizeof(has_composite<const int *A::*, volatile int *B::*>(0))];
bool unrelated(int A::*p, int C::*q) { return p == q; } // expected-error {{comparison of distinct pointer types ('int A::*' and 'int C::*')}}
