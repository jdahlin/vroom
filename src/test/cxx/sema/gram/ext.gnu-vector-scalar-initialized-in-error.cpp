// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:gnu_vector_size] ([impl.clang]): a vector operator's scalar operand
// whose initializer had an error has no value to check against the
// element type; the declaration that uses it is in error with it (GH105486).
__attribute__((__vector_size__(sizeof(double)))) double a;
const long long e = *0; // expected-error {{indirection requires pointer operand ('int' invalid)}}
double f = a - e; // expected-error {{cannot initialize a variable of type 'double' with an rvalue of type '__attribute__((__vector_size__(1 * sizeof(double)))) double' (vector of 1 'double' value)}}
