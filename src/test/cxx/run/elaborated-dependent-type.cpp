/* [basic.lookup.elab]/1: struct T::X and enum T::E ignore the members of
   those names that are no types */
// std: c++20
struct A {
    struct X {
        int n = 2;
    };
    int X;
};
struct B {
    enum E { one = 1 };
    enum F { E };
};
template <class T, class U> int f()
{
    struct T::X x;
    enum U::E e = U::one;
    return x.n + e;
}
template <class T> struct Base {
    struct foo {
        int n = 5;
    };
    int foo;
};
template <class T> struct Derived : Base<T> {
    typedef struct Base<T>::foo type;
};
int main()
{
    Derived<int>::type t;
    return f<A, B>() + t.n - 8;
}
