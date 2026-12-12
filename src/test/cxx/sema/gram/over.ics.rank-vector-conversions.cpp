// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:gnu_vector_size], [ext:clang_ext_vector_type] [impl.clang]: two
// vectors of one size convert (lax, -cc1's default); an extended vector and
// a GNU vector of the same element type and count convert compatibly, which
// is better than a lax conversion.
typedef char char16 __attribute__((__vector_size__(16)));
typedef long long longlong2 __attribute__((__vector_size__(16)));
typedef int int4 __attribute__((__vector_size__(16)));
typedef float float4 __attribute__((__vector_size__(16)));
typedef char char16_e __attribute__((__ext_vector_type__(16)));
typedef short short8_e __attribute__((__ext_vector_type__(8)));
int &f1(char16);
float &f1(longlong2);
void compatible(char16_e c) { int &r = f1(c); (void)r; }
void wrong(char16_e c) { float &r = f1(c); (void)r; } // expected-error {{non-const lvalue reference to type 'float' cannot bind to a value of unrelated type 'int'}}
void neither(short8_e s) { f1(s); } // expected-error {{call to 'f1' is ambiguous}}
                                    // expected-note@-5 {{candidate}}
                                    // expected-note@-5 {{candidate}}
void g(int4);
void g(long);
void lax(float4 f) { g(f); }
