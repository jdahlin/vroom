// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A namespace's or a type's name and then a single ':' in a
// template-argument is a syntax error whatever the names are (clang:
// "unexpected ':' in nested name specifier"); a use of the name the
// declaration declares follows that error, and the namespace and the
// template it names stay what they were.
namespace somens { struct a {}; }
struct C2 { static const int N1 = 1; };
template <typename T> class foo {};
template <int N> struct T1 { typedef unsigned C1; };
foo<somens:a> a2; // expected-error {{unexpected ':' in nested name specifier; did you mean '::'?}}
T1<C2:N1> b2; // expected-error {{unexpected ':' in nested name specifier; did you mean '::'?}}
int c = a; // expected-error {{use of undeclared identifier 'a'}}
somens::a d;
T1<1>::C1 e;
