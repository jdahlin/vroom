// RUN: %clang_cc1 -std=c++11 -fenable-matrix -fsyntax-only -verify %s
// [ext:clang_matrix_type]: the element type and the dimensions are checked.
typedef bool b2 __attribute__((matrix_type(2, 2))); // expected-error {{invalid matrix element type}}
typedef int z __attribute__((matrix_type(0, 2))); // expected-error {{zero matrix size}}
typedef int big __attribute__((matrix_type(1048576, 1))); // expected-error {{matrix row size too large}}
enum E { a };
typedef E e2 __attribute__((matrix_type(2, 2))); // expected-error {{invalid matrix element type}}
typedef float f23 __attribute__((matrix_type(2, 3)));
typedef float f32 __attribute__((matrix_type(3, 2)));
typedef double d23 __attribute__((matrix_type(2, 3)));
float row(f23 a) { return a[1]; } // expected-error {{single subscript expressions are not allowed for matrix values}}
float out_of_range(f23 a) { return a[2][0]; } // expected-error {{matrix row index is outside the allowed range [0, 2)}}
float out_of_columns(f23 a) { return a[0][3]; } // expected-error {{matrix column index is outside the allowed range [0, 3)}}
f23 sum_mismatch(f23 a, f32 b) { return a + b; } // expected-error {{invalid operands to binary expression}}
f23 element_type_mismatch(f23 a, d23 b) { return a + b; } // expected-error {{invalid operands to binary expression}}
f32 product_mismatch(f23 a, f23 b) { return a * b; } // expected-error {{invalid operands to binary expression}}
f23 modulo(f23 a, f23 b) { return a % b; } // expected-error {{invalid operands to binary expression}}
float to_scalar(f23 a) { return a; } // expected-error {{cannot initialize return object}}
f23 from_scalar(float a) { return a; } // expected-error {{cannot initialize return object}}
f32 cast_dims(f23 a) { return (f32)a; } // expected-error {{conversion between matrix types}}
