// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.match.copy]/1, [ext:clang_ext_vector_type]: a class converting to
// one extended vector initializes no other extended vector.
typedef char char16_e __attribute__((__ext_vector_type__(16)));
typedef long long longlong16_e __attribute__((__ext_vector_type__(2)));
template<typename T> struct convertible_to { operator T() const; };
void f2(char16_e); // expected-note {{candidate function not viable}}
void t(convertible_to<longlong16_e> to_ll16e, convertible_to<char16_e> to_c16e) {
  f2(to_c16e);
  f2(to_ll16e); // expected-error {{no matching function for call to 'f2'}}
}
