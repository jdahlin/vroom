// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.stc.dynamic.allocation]/1: an allocation function of the wrong
// type is an error clang recovers from; its class stays usable as a base.
typedef __SIZE_TYPE__ size_t;
class Base {
public:
  static void *operator new(signed char) throw(); // expected-error {{takes type size_t}}
  static int operator new[](size_t) throw(); // expected-error {{must return type 'void *'}}
  static int operator delete(void *); // expected-error {{must return type 'void'}}
};
class Derived : public Base {};
Derived *make(Base *b) { return static_cast<Derived *>(b); }
