/* diag-vxx-flags: -std=c++20  */
/* [temp.class.spec]/10 waives the access checks of a partial specialization's template arguments alone: not of its bases,
   its members or its requires-clause */
class C
{
    class P
    {
    };
};
template <class T, class = void> struct A {
};
template <class T> struct A<T, C::P> {
    C::P member;
};
template <class T> struct A<T *, C::P> : C::P {
};
template <class T, class U>
    requires(sizeof(C::P) > 0)
struct A<T(U), U> {
};
