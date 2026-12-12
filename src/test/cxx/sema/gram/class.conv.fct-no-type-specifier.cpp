// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// Errors whatever the names in conversion function templates: a
// punctuator after operator starts no conversion-type-id, and a
// parameter U::* has no type-specifier ([dcl.type]/2; a member has no
// parenthesized initializer for the ( to start instead).
struct S {
  template <typename T, int N> operator(T (&)[N])(); // expected-error {{expected ')'}} expected-note {{to match this '('}} expected-error {{a type specifier is required for all declarations}}
  template <typename T, typename U> operator T (U::*)()() const { return 0; } // expected-error {{a type specifier is required for all declarations}} expected-error {{conversion function cannot have any parameters}} expected-error {{cannot specify any part of a return type in the declaration of a conversion function}} expected-error {{conversion function cannot convert to a function type}}
};
