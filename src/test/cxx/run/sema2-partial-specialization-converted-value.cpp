/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.deduct.type]/17: a partial specialization's value, deduced from an
   array's bound or an argument of another type, takes the type its parameter
   declares, which names another template parameter; one that type cannot hold
   matches nothing */
template <int> struct Constant {
};
template <class T> struct M {
    template <class> struct Bound { static const int v = 0; };
    template <class U, T N> struct Bound<U[N]> { static const int v = N; };
    template <class U, T N> struct Bound<U (&)[N]> { static const int v = N + 10; };
    template <class U, T N> struct Bound<const U[N]> { static const int v = N + 20; };

    template <class> struct Ordered { static const int v = 0; };
    template <class U, T N> struct Ordered<U[N]> { static const int v = 1; };
    template <class U> struct Ordered<U[4]> { static const int v = 2; };

    template <class> struct Declared;
    template <class U, T N> struct Declared<U[N]> { static const int v = N; };

    template <class> struct Of { static const int v = 0; };
    template <T N> struct Of<Constant<N>> { static const int v = N; };

    template <auto...> struct List { static const int v = 0; };
    template <T N, int K> struct List<N, K> { static const int v = N; };

    template <auto> struct Object { static const int v = 0; };
    template <T *P> struct Object<P> { static const int v = 1; };
};
template <class, class> struct Pair { static const int v = 0; };
template <class S, S N> struct Pair<S, char[N]> { static const int v = N; };
template <class, class> struct Reversed { static const int v = 0; };
template <class S, S N> struct Reversed<char[N], S> { static const int v = N; };
struct Empty {
};
int n;
int main()
{
    if (M<int>::Bound<char[4]>::v != 4 || M<unsigned>::Bound<char[5]>::v != 5)
        return 1;
    if (M<int>::Bound<char (&)[4]>::v != 14 ||
        M<unsigned>::Bound<const char[4]>::v != 24)
        return 2;
    if (M<signed char>::Bound<char[200]>::v != 0)
        return 3;
    if (M<int>::Declared<char[6]>::v != 6)
        return 4;
    if (M<long>::Of<Constant<3>>::v != 3)
        return 5;
    if (M<long>::List<1, 2>::v != 1 || M<signed char>::List<1000, 2>::v != 0)
        return 6;
    if (M<const int>::Object<&n>::v != 1 || M<long>::Object<&n>::v != 0)
        return 7;
    if (Pair<int, char[4]>::v != 4 || Pair<signed char, char[200]>::v != 0 ||
        Pair<Empty, char[2]>::v != 0)
        return 8;
    if (Reversed<char[4], int>::v != 4)
        return 9;
    if (M<int>::Ordered<char[4]>::v != 2 || M<int>::Ordered<char[3]>::v != 1)
        return 10;
    return 0;
}
