// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.param]/6: a vector type is no type a non-type template-parameter
// may have before C++20 (clang takes it as structural from C++20).
typedef __attribute__((ext_vector_type(4))) int VI4;
typedef __attribute__((vector_size(16))) float GV;
template <VI4> struct VectorInt; // expected-error {{a non-type template parameter cannot have type 'VI4' (vector of 4 'int' values) before C++20}}
template <GV> struct VectorFloat; // expected-error {{a non-type template parameter cannot have type 'GV' (vector of 4 'float' values) before C++20}}
