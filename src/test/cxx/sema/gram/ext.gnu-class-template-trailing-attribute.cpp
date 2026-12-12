// RUN: %clang_cc1 -std=gnu++98 -fsyntax-only -verify %s
// [ext:gnu_attributes]: a class template defined with a GNU attribute
// after its body that changes nothing (transparent_union, which clang
// ignores in C++) is a class template still.
template <typename T>
union Tu { T b; } __attribute__((transparent_union)); // expected-warning {{'transparent_union' attribute ignored}}
template <typename T>
struct S { T x; } __attribute__((unused));
Tu<int> u;
S<char> s;
void use() { u.b = 1; s.x = 'a'; }
