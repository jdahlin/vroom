// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.deduct.call]/6, CWG115: a template-id naming specializations of
// several function templates is an overload set; for a parameter of the
// template parameter's own type it deduces nothing.
template <typename T> int f(T); // expected-note 2 {{candidate template ignored: couldn't infer template argument 'T'}}
template <typename T> int g(T) { return 1; }
template <typename T> int g(T, int) { return 2; }
template <typename T> int q(T, int (*p)(int)) { return p(0); }
int k3 = f(&g<int>); // expected-error {{no matching function for call to 'f'}}
int k4 = f(g<int>); // expected-error {{no matching function for call to 'f'}}
int k5 = q(1, &g<int>);
int k6 = q(1, g<int>);
