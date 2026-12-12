// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify -Wno-c11-extensions %s
// [ext:clang_atomic] an _Atomic of class type list-initialized: its one
// clause an expression of that class initializes it; any other list is
// clang's "illegal initializer type".
struct X { X(int); X(); };
_Atomic(X) a1{X(0)};
_Atomic(X) a2 = {X(0)};
struct Y { _Atomic(X) a; _Atomic(int) b; };
Y y = {{X(0)}, 4};
_Atomic(X) b1{0}; // expected-error {{illegal initializer type '_Atomic(X)'}}
_Atomic(X) b2 = {}; // expected-error {{illegal initializer type '_Atomic(X)'}}
_Atomic(X) b3{X(0), X(1)}; // expected-error {{illegal initializer type '_Atomic(X)'}}
