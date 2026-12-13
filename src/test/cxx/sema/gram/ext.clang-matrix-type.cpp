// RUN: %clang_cc1 -std=c++11 -fenable-matrix -fsyntax-only -verify %s
// expected-no-diagnostics
// [ext:clang_matrix_type]: matrix_type(R, C) on a typedef, an alias, an alias
// template and in a type-id; layout is rows * columns elements, aligned as one.
typedef float m4x3 __attribute__((matrix_type(4, 3)));
using mi2 = int __attribute__((matrix_type(2, 2)));
template <class T, unsigned long R, unsigned long C>
using matrix = T __attribute__((matrix_type(R, C)));
static_assert(sizeof(m4x3) == 48 && alignof(m4x3) == 4, "");
static_assert(sizeof(mi2) == 16, "");
static_assert(sizeof(matrix<char, 3, 5>) == 15 && alignof(matrix<double, 2, 2>) == 8, "");
static_assert(sizeof(int __attribute__((matrix_type(3, 3)))) == 36, "");
template <class T, unsigned long R>
void rows(matrix<T, R, 10> &) {}
void use() { matrix<float, 7, 10> m; rows(m); }
template <typename T> struct X0;
template <typename T, unsigned N> struct X0<T __attribute__((matrix_type(N, 3)))> { static const unsigned value = 0; };
// subscripts, assignment, operators and casts
typedef float f23 __attribute__((matrix_type(2, 3)));
typedef float f32 __attribute__((matrix_type(3, 2)));
typedef double d23 __attribute__((matrix_type(2, 3)));
float element(f23 a, unsigned i, unsigned j) { return a[1][2] + a[i][j]; }
void assign(f23 &a, f23 b) { a = b; a[0][0] = 1.0f; }
f23 add(f23 a, f23 b) { return a + b - a; }
f23 scale(f23 a, float s) { return a * s / s + s; }
float use_const(const f23 &a) { return a[1][1]; }
f23 &make_a();
f32 &make_b();
decltype(make_a() * make_b()) product;
static_assert(sizeof(product) == 16, "");
d23 convert(f23 a) { return (d23)a; }
