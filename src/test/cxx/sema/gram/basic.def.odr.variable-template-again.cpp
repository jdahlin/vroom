// RUN: %clang_cc1 -std=c++17 -fsyntax-only %s
// [basic.def.odr]: a variable template is defined once.
template <class T> T value = T(1);
template <class T> T value = T(2);
