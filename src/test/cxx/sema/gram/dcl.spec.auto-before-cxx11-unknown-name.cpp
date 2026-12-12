// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// Before C++11, auto followed by a name no lookup finds is clang's C++11
// placeholder with that name as the declarator-id (auto x(ts...)), not a
// type-name.  [expr.prim.lambda]/5: generic lambdas are C++14's; clang
// reports a placeholder parameter at the template's definition.
template <typename... Ts> void f(Ts... ts) { // expected-warning {{variadic templates are a C++11 extension}}
  auto x(ts...); // expected-warning {{'auto' type specifier is a C++11 extension}}
}
int g() {
  auto y(1); // expected-warning {{'auto' type specifier is a C++11 extension}}
  return y;
}
struct A { template <class T> A(T); };
template <class T> struct B {
  int x;
  void m() {
    (void)[&](auto p) { int y = x; }; // expected-error {{'auto' not allowed in lambda parameter before C++14}}
                                      // expected-warning@-1 {{lambdas are a C++11 extension}}
                                      // expected-warning@-2 {{'auto' type specifier is a C++11 extension}}
  }
};
// (its instantiation analyses the lambda as the generic one clang makes)
template <class T> struct D { // expected-note {{in instantiation of default member initializer}}
  int x;
  A a = [&](auto p) { int y = x; }; // expected-error {{'auto' not allowed in lambda parameter before C++14}}
                                    // expected-warning@-1 {{lambdas are a C++11 extension}}
                                    // expected-warning@-2 {{'auto' type specifier is a C++11 extension}}
                                    // expected-warning@-3 {{default member initializer for non-static data member is a C++11 extension}}
                                    // expected-warning@-4 {{template argument uses unnamed type}}
                                    // expected-note@-5 {{while substituting}}
                                    // expected-note@-6 {{unnamed type used}}
};
D<int> d; // expected-note {{in evaluation of exception}}
