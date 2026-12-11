// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// __builtin_operator_new and __builtin_operator_delete call a usual global
// allocation or deallocation function; C++98 has no sized deallocation.
typedef __SIZE_TYPE__ size_t;
namespace std { struct nothrow_t {}; }
void *operator new(size_t, bool); // expected-note {{non-usual 'operator new' declared here}}
void operator delete(void *, bool); // expected-note {{non-usual 'operator delete' declared here}}
void *operator new(size_t, const std::nothrow_t &) throw();
void operator delete(void *, size_t); // expected-note {{non-usual 'operator delete' declared here}}
void f(void *p, std::nothrow_t n) {
  __builtin_operator_delete(__builtin_operator_new(4));
  __builtin_operator_delete(__builtin_operator_new(4, n));
  __builtin_operator_new(42, true); // expected-error {{call to '__builtin_operator_new' selects non-usual allocation function}}
  __builtin_operator_delete(p, true); // expected-error {{call to '__builtin_operator_delete' selects non-usual deallocation function}}
  __builtin_operator_delete(p, size_t(4)); // expected-error {{call to '__builtin_operator_delete' selects non-usual deallocation function}}
}
