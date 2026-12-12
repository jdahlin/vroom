// RUN: %clang_cc1 -std=c++98 -fsyntax-only -Wno-c++11-extensions -verify %s
// [class.dtor]/12: at the definition of a virtual destructor the
// deallocation function is looked up as for delete this: an ambiguous
// lookup, no usual deallocation function, or a deleted one is an error
// there.
typedef __decltype(sizeof(0)) size_t;
struct A { void operator delete(void *); }; // expected-note {{member found by ambiguous name lookup}}
struct B { void operator delete(void *); }; // expected-note {{member found by ambiguous name lookup}}
struct C : A, B { virtual ~C(); };
C::~C() {} // expected-error {{member 'operator delete' found in multiple base classes of different types}}
struct D { void operator delete(void *, int); virtual ~D(); }; // expected-note {{member 'operator delete' declared here}}
D::~D() {} // expected-error {{no suitable member 'operator delete' in 'D'}}
struct F {
  void operator delete(void *, size_t);
  void operator delete(void *) = delete; // expected-note {{explicitly marked deleted here}}
  virtual ~F();
};
F::~F() {} // expected-error {{attempt to use a deleted function}}
struct H { void operator delete(void *, size_t); virtual ~H(); };
H::~H() {}
class I { void operator delete(void *); public: virtual ~I(); };
I::~I() {}
