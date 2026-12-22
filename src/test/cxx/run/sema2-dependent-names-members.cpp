/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.ref], [temp.names]/5, [class.dtor]: members of dependent objects and
   of the current instantiation */
struct Inner { int v = 1; };
struct M : Inner {
    int w = 2;
    template <int N> int add(int a) const { return a + N + w; }
    template <class U> static constexpr int size = sizeof(U);
    int operator+(int a) const { return w + a; }
    operator int() const { return 40; }
    template <class U> operator U *() const { return nullptr; }
    int f() const { return 3; }
    template <int N> int operator()() const { return N; }
};
void *operator new(decltype(sizeof 0), void *p) noexcept { return p; }
int destroyed;
struct D { ~D() { ++destroyed; } };

/* E5, E6 */
template <class T> int dotted(T t, T *p)
{
    return t.template add<1>(1) + p->template add<2>(1) + t.Inner::v +
           p->Inner::v + t.T::w + p->T::f() + t.template size<char>;
}
template <class T> int qualified_dependent(M m, T t)
{
    return m.M::template add<1>(t);
}
/* E7 */
template <class T> int operators(T t, T *p)
{
    int *q = t.operator int *();
    return t.operator+(1) + p->operator int() + (q == nullptr) +
           t.template operator()<6>() + p->template operator()<7>();
}
/* E8 */
template <class T> void destroy(T *p, T *q) { p->~T(); q->T::~T(); }
typedef int Integer;
template <class T> void scalar(T *p)
{
    p->~T();
    p->T::~T();
    p->Integer::~Integer();
}
/* E9, E10, E11 */
template <class T> struct Base { int inherited = 9; template <int N> int g() { return N; } };
template <class T> struct Derived : Base<T> {
    int own = 1;
    template <int N> int f() { return N + own; }
    int use()
    {
        return this->inherited + this->template g<2>() + this->template f<3>() +
               Derived::own + Base<T>::inherited + this->Base<T>::inherited;
    }
    operator int() const { return 8; }
    int converted() { int x = *this; return x; }
};
template <int N, class T> int picked(T) { return N; }
struct Tag {};
int declared_later(Tag, int) { return 11; }
template <class T> int unqualified(T t) { return picked<4>(t) + declared_later(t, 1); }

/* E4, E5: conversion functions by address, static member function
   template-ids not called, the address of a static overload set called */
struct Addressed {
    template <int N> static int number() { return N; }
    static int twice(int a) { return a * 2; }
    static int twice(char) { return 0; }
    operator int() { return 8; }
    operator long() { return 9; }
};
template <class T> int converted(T t)
{
    int (T::*to_int)() = &T::operator int;
    long (T::*to_long)() = &T::operator long;
    return (t.*to_int)() + static_cast<int>((t.*to_long)());
}
template <class T> int uncalled(T t, T *p)
{
    int (*a)() = &t.template number<3>;
    int (*b)() = p->template number<4>;
    return a() + b() + (&T::twice)(2);
}

int main()
{
    M m;
    if (dotted(m, &m) != (1 + 1 + 2) + (1 + 2 + 2) + 1 + 1 + 2 + 3 + 1)
        return 1;
    Addressed addressed;
    int (Addressed::*plain)() = &Addressed::operator int;
    if (converted(addressed) != 17 || (addressed.*plain)() != 8)
        return 8;
    if (uncalled(addressed, &addressed) != 11)
        return 9;
    if (qualified_dependent(m, 1) != 4)
        return 7;
    if (operators(m, &m) != 3 + 40 + 1 + 6 + 7)
        return 2;
    alignas(D) unsigned char a[sizeof(D)], b[sizeof(D)];
    destroy(new (static_cast<void *>(a)) D, new (static_cast<void *>(b)) D);
    if (destroyed != 2)
        return 3;
    int i = 0;
    scalar(&i);
    Derived<int> d;
    if (d.use() != 9 + 2 + 4 + 1 + 9 + 9)
        return 4;
    if (d.converted() != 8)
        return 5;
    if (unqualified(Tag{}) != 15)
        return 6;
    return 0;
}
