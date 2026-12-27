// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// [dcl.spec.auto]: a non-static data member of placeholder type is reported,
// and stays a member.
struct S {
    int a = 0;
    auto x = 1; // expected-error {{'auto' not allowed in non-static struct member}}
};
void f() { S s{0, 1}; }
