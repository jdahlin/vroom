// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.init.aggr]: an aggregate member with no elements takes no clause
// without braces.
struct E {};
struct S { int a; E e; int b; };
S one = {1, {}, 2};
S two = {1, 2}; // expected-error {{requires explicit braces}}
