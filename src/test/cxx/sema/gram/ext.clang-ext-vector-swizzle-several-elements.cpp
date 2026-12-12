// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:clang_ext_vector_type]: a swizzle of several elements is a vector
// of them; one naming an element beyond the vector's is an error.
typedef float float4 __attribute__((ext_vector_type(4)));
typedef float float2 __attribute__((ext_vector_type(2)));
float2 f(float4 v) { return v.zw; }
float4 g(float4 v) { return v.wzyx; }
float2 h(float4 v) { return v.s13; }
float2 i(float4 v) { return v.hi; }
float2 j(float2 v) { return v.xz; } // expected-error {{vector component access exceeds type 'float2' (vector of 2 'float' values)}}
