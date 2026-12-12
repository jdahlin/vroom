// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -fsyntax-only -verify %s
// [class.copy.elision]/3, [dcl.init.ref]: before C++23 a returned name is
// the lvalue it names when the result is a reference, in an instantiation
// as anywhere: an rvalue reference result cannot bind to it.
struct MoveOnly { MoveOnly(); };
template <class T> T &&test3(T &&x) { return x; } // expected-error {{cannot bind to lvalue of type}}
template MoveOnly& test3<MoveOnly&>(MoveOnly&);
template MoveOnly &&test3<MoveOnly>(MoveOnly &&); // expected-note {{in instantiation of function template specialization}}
template <class T> T &pass(T &x) { return x; }
template int &pass<int>(int &);
