// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
// [dcl.fct.default]/9: parameters are in scope in default arguments;
// unevaluated uses and shadowed names in lambdas are valid.

void a(int x, int y = sizeof x);
void b(int x, int y = [] {
    int x = 1;
    return x;
}());
void c(int x, int y = sizeof([] { return sizeof(x); }));
struct MemberDefault {
    int x;
    void f(int n = [] {
        int x = 1;
        return x;
    }());
    void g(int n = sizeof(x));
};
