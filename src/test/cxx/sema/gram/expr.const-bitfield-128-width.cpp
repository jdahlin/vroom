// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify -verify-ignore-unexpected=note %s
struct S {
    int a : (unsigned __int128)1 << 70; // expected-error {{bit-field}}
};
