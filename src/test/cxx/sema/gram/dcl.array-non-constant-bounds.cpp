// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify -Wno-vla-cxx-extension %s
// [dcl.array]/1, [ext:clang_vla]: array bounds that are not constant
// expressions, where a bound may be variable and where none may.

struct S { int size() const; };

// a call of a function that is not constexpr: the run's value, a VLA
void call_bound(S vec) { (void)sizeof(int[vec.size()]); }

// a consteval call in a bound is an immediate invocation even in an
// immediate function
consteval int undefined(); // expected-note {{declared here}}
consteval void immediate() {
    int a[undefined()]; // expected-error {{call to consteval function 'undefined' is not a constant expression}} expected-note {{undefined function 'undefined' cannot be used in a constant expression}} expected-error {{variable of non-literal type 'int[undefined()]' cannot be defined in a constexpr function before C++23}}
}

// a VLA in a constexpr function before C++23
constexpr int f(int n) { int a[n]; return 0; } // expected-error {{variable of non-literal type 'int[n]' cannot be defined in a constexpr function before C++23}}

// where no bound may be variable, one no fold makes constant
int (*const_fold)[12] = new int[3][&const_fold + 12 - &const_fold]; // expected-error {{array size is not a constant expression}} expected-note {{cannot refer to element 12 of non-array object in a constant expression}}

// a non-type template parameter of variably modified type
int gn;
template<int (&A)[gn]> struct Y {}; // expected-error {{non-type template parameter of variably modified type 'int (&)[gn]'}}
