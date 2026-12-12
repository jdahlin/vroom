// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.arg.template]/3: B's parameter, of type T, takes values A's int
// parameter does not hold when T is long long (a narrowing conversion),
// so X5 is no argument for it; with T int, or A's long long, it is.
template <int> struct X5 {};
template <long long> struct X5b {};
template <typename T,
          template <T> class B = X5> // expected-error {{cannot be narrowed from type 'long long' to 'int'}} \
                                     // expected-note {{has different template parameters}} \
                                     // expected-note {{previous template template parameter is here}}
struct X6 {};
X6<int> x6a;
X6<long long> x6b; // expected-note {{while checking a default template argument used here}}
X6<long long, X5b> x6c;
X6<int, X5b> x6d;
