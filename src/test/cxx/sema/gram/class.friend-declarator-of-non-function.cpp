// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A friend declaration with a declarator declares a function
// ([class.friend]/3): a data member or a variable is no friend.
struct O { struct I { int f; }; };
int g;
struct B { friend int O::I::f; }; // expected-error {{friends can only be classes or functions}}
struct D { friend int g; }; // expected-error {{friends can only be classes or functions}}
