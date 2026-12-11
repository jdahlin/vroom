// [class.ctor]/1, until C++20: a constructor may be named by a template-id
// of its class.
template <class T>
struct X {
    X();
    X<T>(int);
};
X<int> x(1);
// ... and [class.copy.ctor]/1: a const result copies into no X& only class
struct Foo {
    Foo();
    Foo(Foo &);
};
