// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A namespace's name and then a single ':' in a template-argument is a
// syntax error whatever the names are (clang: "unexpected ':' in nested
// name specifier"); a use of a name it holds
// (a) is a follow-on of that error.
namespace somens { struct a {}; }
template <typename T> class foo {};
foo<somens:a> a2; // expected-error {{unexpected ':' in nested name specifier; did you mean '::'?}}
int c = a; // expected-error {{use of undeclared identifier 'a'}}
