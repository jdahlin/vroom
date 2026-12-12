// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.class.spec.match]/1.2, [temp.class.order]: X<T, int> and X<int, T>
// both match X<int, int> and neither is more specialized.
template <typename T1, typename T2> struct X { };
template <typename T> struct X<T, int> { }; // expected-note {{partial specialization matches [with T = int]}}
template <typename T> struct X<int, T> { }; // expected-note {{partial specialization matches [with T = int]}}
X<int, int> a; // expected-error {{ambiguous partial specializations of 'X<int, int>'}}
X<char, int> b;
X<int, char> c;
