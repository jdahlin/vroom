// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -fsyntax-only -verify %s
// [temp.deduct]/5, /8: a default template argument ill-formed for the
// arguments (through an alias template's type-id) is a substitution
// failure: the candidate is dropped, and with no other the call has no
// viable function.
template <bool, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { typedef T type; };
template <class T> struct is_int { static const bool value = false; };
template <> struct is_int<int> { static const bool value = true; };
template <class T> using if_int = typename enable_if<is_int<T>::value>::type;
template <class T> using if_not_int = typename enable_if<!is_int<T>::value>::type;

template <class T, class = if_int<T> > int pick(T) { return 1; }
template <class T, class = if_not_int<T> > long pick(T, int = 0) { return 2; }
int a = sizeof(pick(1));
int b = sizeof(pick('c'));

template <class T, class = if_int<T> > void only() {} // expected-note {{candidate template ignored}}
void use() { only<char>(); } // expected-error {{no matching function for call to 'only'}}
