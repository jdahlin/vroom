// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -fsyntax-only -verify %s
// [dcl.spec.auto] ([impl.clang]): a variable whose initializer's error
// left its placeholder type undeduced; a use of it is a follow-on of that
// error, which clang does not report (the declaration below is ill-formed
// for its own error).
auto y = [](auto &v) -> void {}; // expected-error {{'auto' not allowed in lambda parameter}}
int bad = sizeof(__decltype(y)) + undeclared; // expected-error {{use of undeclared identifier 'undeclared'}}
