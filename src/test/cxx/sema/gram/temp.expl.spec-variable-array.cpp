// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify -Wno-c++14-extensions -Wno-c++11-extensions %s
// expected-no-diagnostics
// [temp.spec]: array declarators in variable template specializations.
template<typename T> extern T var[];
template<typename T> T var[] = { 1, 2, 3 };
template<> char var<char>[] = "hello";
template<typename T> char var<T*>[] = "pointer";
int a = sizeof(var<int>);
int b = sizeof(var<char>);
