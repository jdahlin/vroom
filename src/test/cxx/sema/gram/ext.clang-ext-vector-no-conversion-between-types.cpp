// RUN: %clang_cc1 -std=c++98 -flax-vector-conversions=all -fsyntax-only -verify %s
// [ext:clang_ext_vector_type] there is no conversion between two different
// extended vector types, even with lax vector conversions: a parameter or
// variable of one is not initialized from the other; a scalar is splat.
typedef char char16_e __attribute__((__ext_vector_type__(16)));
typedef long long longlong2_e __attribute__((__ext_vector_type__(2)));
typedef int int4_e __attribute__((__ext_vector_type__(4)));
typedef float float4_e __attribute__((__ext_vector_type__(4)));
void f2(char16_e); // expected-note {{candidate function not viable}}
void a(longlong2_e v) { f2(v); } // expected-error {{no matching function for call to 'f2'}}
void b(int4_e v) { float4_e w = v; } // expected-error {{cannot initialize a variable of type 'float4_e'}}
void c(int4_e v) { int4_e w = v; f2('a'); }
