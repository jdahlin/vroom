/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.deduct.type]/13: a member template's partial specialization whose
   parameter's type names a parameter of the class template around it matches
   only a value of that type */
int one(int);
int two(int, long);
int quiet(int) noexcept;
struct S {
    int member;
    int function(int);
};
template <class T> struct M {
    template <auto> struct Both { static const int v = 0; };
    template <class U, auto (*P)(T, U)> struct Both<P> { static const int v = 1; };

    template <auto> struct Placeholder { static const int v = 0; };
    template <auto (*P)(T)> struct Placeholder<P> { static const int v = 1; };

    template <auto> struct Written { static const int v = 0; };
    template <class U, int (*P)(T, U)> struct Written<P> { static const int v = 1; };

    template <auto> struct Returned { static const int v = 0; };
    template <class U, U (*P)(T)> struct Returned<P> { static const int v = 1; };

    template <auto> struct Member { static const int v = 0; };
    template <class C, T C::*P> struct Member<P> { static const int v = 1; };

    template <auto> struct Function { static const int v = 0; };
    template <class C, int (C::*P)(T)> struct Function<P> { static const int v = 1; };
};
template <class T> constexpr int matches =
    M<T>::template Both<two>::v + M<T>::template Placeholder<one>::v +
    M<T>::template Written<two>::v + M<T>::template Returned<one>::v +
    M<T>::template Member<&S::member>::v +
    M<T>::template Function<&S::function>::v;
int main()
{
    if (matches<int> != 6)
        return 1;
    if (matches<long> != 0)
        return 2;
    if (M<int>::Returned<quiet>::v != 1)
        return 3;
    return 0;
}
