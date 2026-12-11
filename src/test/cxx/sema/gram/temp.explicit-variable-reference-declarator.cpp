// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.explicit]/3: a variable template's explicit instantiation with a
// reference declarator.
int x;
template <class T> T &r = x;
template int &r<int>;
