// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.dtor]/1: the class-name after ~ may be a simple-template-id that
// names the class; [class.ctor]/1: a constructor's is the
// injected-class-name, without template arguments.
template <typename T> struct A { A(); ~A<T>(); };
template <typename T> A<T>::A<T>() {} // expected-error {{out-of-line constructor for 'A' cannot have template arguments}}
template <typename T> A<T>::~A<T>() {}
A<int> a;

template <typename T> struct B { ~B(); };
template <typename T> B<T>::~B<int>() {} // expected-error {{expected the class name after '~' to name the enclosing class}}

template <typename T> struct C { ~C(); };
template <typename T> C<T>::~C<T>() {}
C<long> c;
