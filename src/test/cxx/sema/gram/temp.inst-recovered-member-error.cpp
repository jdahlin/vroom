// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// [temp.inst]: a constructor X(X) is reported in the instantiation; the
// specialization is still made, so a later use of it goes on.
template <class V, class T> struct A {
    A();
    A(A &);
    A(A<V, T>); // expected-error {{copy constructor must pass its first argument by reference}}
};
int x = sizeof(A<int, int>) + y; // expected-error {{use of undeclared identifier 'y'}} expected-note {{in instantiation of}}
A<int, int> b;
int z = sizeof(b);
