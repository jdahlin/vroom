// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// clang declares __builtin_is_within_lifetime from C++20 only: before it the
// name is undeclared.
static const int i1 = 0;
static_assert(__builtin_is_within_lifetime(&i1), ""); // expected-error {{use of undeclared identifier '__builtin_is_within_lifetime'}}
