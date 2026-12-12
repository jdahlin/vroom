// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:gnu_restrict] __restrict among the decl-specifiers qualifies the
// type they name (C11 6.7.3/2): a pointer, or a reference that keeps no
// qualifier; any other type is an error, which a substitution fails for.
template <typename T> void f2(__restrict T x) {} // expected-note {{candidate template ignored: substitution failure [with T = int]: restrict requires a pointer or reference ('int' is invalid)}}
void f3() { f2<int *>(0); }
void f4() { f2<int>(0); } // expected-error {{no matching function for call to 'f2'}}
typedef int *P;
typedef int &R;
void g(__restrict P p, __restrict R r);
void h(__restrict int i); // expected-error {{restrict requires a pointer or reference ('int' is invalid)}}
typedef void F();
typedef F __restrict G; // expected-error {{restrict requires a pointer or reference ('F' (aka 'void ()') is invalid)}}
template <class T> struct add_restrict { typedef T __restrict type; };
add_restrict<int()>::type *fp;
add_restrict<int *>::type ip;
