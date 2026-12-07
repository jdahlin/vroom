// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify -verify-ignore-unexpected=note %s
// [dcl.init]/6: zero-initialization of a reference member performs no initialization.
int n;
struct Member {
    Member() : a(n) {}
    constexpr Member(int &a) : a(a) {}
    int &a;
};
struct NonConstexpr {
    Member m;
};
constexpr NonConstexpr nc = NonConstexpr(); // expected-error {{must be initialized by a constant expression}}
struct Constexpr {
    constexpr Constexpr() : m(n) {}
    Member m;
};
constexpr Constexpr c = Constexpr();
