// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:gnu_zero_length_array]: a flexible array member's elements are never
// destroyed, so one of a class with a destructor is clang's error; a
// zero-length array has no element and is accepted.
struct F { ~F(); };
struct B { int n; F f[]; }; // expected-error {{flexible array member 'f' of type 'F[]' with non-trivial destruction}}
struct C { int n; F f[0]; ~C() {} };
