// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
struct V { int v = 1; };
struct A : virtual V { int a = 2; };
struct B : virtual V { int b = 3; };
struct C : A, B {};
C c;
static_assert(static_cast<const V*>(static_cast<const A*>(&c)) ==
              static_cast<const V*>(static_cast<const B*>(&c)), "");
