// RUN: %clang_cc1 -std=c++98 -Wno-c++14-extensions -fsyntax-only -verify %s
// [basic.link]/11: every declaration of a variable template gives it the
// same type: its template parameter and a fundamental type never are.
template<typename T> T v = T();
template<typename T> extern T v; // expected-note {{previous declaration is here}}
template<typename T> extern int v; // expected-error {{redeclaration of 'v' with a different type: 'int' vs 'T'}}
template<typename T> int w; // expected-note {{previous definition is here}}
template<typename U> extern U w; // expected-error {{redeclaration of 'w' with a different type: 'U' vs 'int'}}
