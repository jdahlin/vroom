/* [temp.arg.nontype]/2: a value-dependent argument of a parameter of class
   type is an object of the class where the alias names a member of it (GCC's
   nontype-class63.C); [temp.over.link]/6: template template-parameters of a
   friend template and of its redeclaration are the same (ttp23.C) */
// std: c++20
struct n {
    constexpr n(int a) : i(a + 1)
    {
    }
    int i;
};
template <n N> using member_type = decltype(N.i);
template <n N> struct Held {
    static constexpr int value = N.i;
};
template <int X> int f()
{
    using type = member_type<X>;
    type made = Held<X>::value;
    return made;
}

template <typename T> struct A {
};
template <template <typename> class P> struct B {
    int value = 5;
    template <template <typename> class Q> friend int foo(const B<Q> &a);
};
template <template <typename> class Q> int foo(const B<Q> &a)
{
    return a.value;
}

int main()
{
    if (f<3>() != 4)
        return 1;
    B<A> a;
    return foo(a) == 5 ? 0 : 2;
}
