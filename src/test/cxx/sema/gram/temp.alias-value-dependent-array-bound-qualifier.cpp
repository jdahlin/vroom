// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -fsyntax-only -verify %s
// [temp.alias]/2, [temp.dep.type]/9: an alias template's array bound
// named by its parameter, given a value-dependent argument, is a
// dependent array type; as a nested-name-specifier its members are not
// looked up before instantiation.  Its use with a non-class argument is
// still checked.
template <int V> using Z = int[V]; // expected-note {{declared here}}
template <class, class> struct A;
template <class T> struct A<T, typename Z<T(0)>::X>;
template <class T> struct A<T, typename Z<sizeof(T)>::X>;
template <class T> struct B { typedef Z<sizeof(T)> Y; };
typedef Z<2>::X bad; // expected-error {{type 'Z<2>' (aka 'int[2]') cannot be used prior to '::' because it has no members}}
