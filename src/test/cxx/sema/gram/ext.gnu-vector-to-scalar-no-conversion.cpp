// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:gnu_vector_size] ([impl.clang]): a vector converts implicitly to no
// scalar, of whatever size.
typedef float fltx2 __attribute__((__vector_size__(8)));
void accept_bool(bool); // expected-note {{candidate function not viable}}
void accept_long(long); // expected-note {{candidate function not viable}}
void t1(fltx2 v) { accept_bool(v); } // expected-error {{no matching function for call to 'accept_bool'}}
void t2(fltx2 v) { accept_long(v); } // expected-error {{no matching function for call to 'accept_long'}}
void t3(fltx2 v) { long l = v; } // expected-error {{cannot initialize a variable of type 'long' with an lvalue of type 'fltx2'}}
