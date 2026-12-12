// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A nested-name-specifier whose first name no declaration has is an
// error whatever the rest of the declaration is (clang: "use of
// undeclared identifier"), at namespace scope, in a block and in a
// base-specifier.
std::x y; // expected-error {{use of undeclared identifier 'std'}}
void g() { std::z w; } // expected-error {{use of undeclared identifier 'std'}}
class A : public std::exception {}; // expected-error {{use of undeclared identifier 'std'}} expected-error {{expected class name}}
