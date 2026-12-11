// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// A function cast to a reference to another function type is an lvalue of
// that type (the cast notation's too), never a constant expression's result.
void f(int);
void g()
{
    void (&r)() = (void (&)())f;
    void (&s)() = reinterpret_cast<void (&)()>(f);
    (void)r;
    (void)s;
}
constexpr int (&c1)() = reinterpret_cast<int (&)()>(f); // expected-error {{constant expression}} expected-note {{reinterpret_cast}}
constexpr int (&c2)() = (int (&)())f; // expected-error {{constant expression}} expected-note {{reinterpret_cast}}
