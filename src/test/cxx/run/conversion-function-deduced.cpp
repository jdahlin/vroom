// [class.conv.fct], [dcl.spec.auto]/3: conversion functions whose type is
// deduced from their return statements (operator auto, decltype(auto),
// auto *), and abbreviated function templates declared before their
// definitions ([dcl.fct]/22).
template <class T> concept Wide = sizeof(T) >= 4;

struct A {
    int v;
    operator auto() const { return v; }
};
struct B {
    operator decltype(auto)() { return 2.5; }
};
struct C {
    int x = 3;
    operator auto *() { return &x; }
};

int twice(Wide auto x);
struct S {
    int v;
    S(Wide auto a);
    int plus(auto b);
};

int main()
{
    A a{4};
    int i = a;
    double d = B();
    C c;
    int *p = c;
    S s(5);
    int t = twice(6) + s.plus(7);
    return (i == 4 && d == 2.5 && *p == 3 && t == 24) ? 0 : 1;
}

int twice(Wide auto x) { return 2 * x; }
S::S(Wide auto a) : v(a) {}
int S::plus(auto b) { return v + b; }
