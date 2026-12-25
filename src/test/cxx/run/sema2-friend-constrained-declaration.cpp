/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.friend]/9, [namespace.memdef]/3: a constrained friend template of a
   class template only declared, its constraint of no enclosing parameter,
   is the namespace's: declared there first by the friend declaration, found
   by argument-dependent lookup alone until the namespace declares it, and
   the same one for every specialization */
namespace N
{
template <class T> concept Small = sizeof(T) <= 4;
template <class T> struct S {
    template <class U> requires Small<U> friend int head(S, U);
    template <Small U> friend int typed(S, U);
    template <int K> requires (K > 0) friend int counted(S);
};
/* instantiated before the namespace declares it */
S<double> early;
template <Small U> int typed(S<double>, U)
{
    return 6;
}
template <class U> requires Small<U> int head(S<int>, U)
{
    return 1;
}
template <Small U> int typed(S<int>, U)
{
    return 2;
}
template <class U> requires Small<U> int head(S<long>, U)
{
    return 3;
}
template <int K> requires (K > 0) int counted(S<char>)
{
    return K;
}
} // namespace N

template <class T> struct Later {
    template <class U> friend int later(Later, U) requires N::Small<U>;
};
template <class U> int later(Later<int>, U) requires N::Small<U>
{
    return 4;
}

int main()
{
    N::S<long> l;
    N::S<int> i;
    N::S<char> c;
    Later<int> x;
    if (head(i, 1) != 1 || typed(i, 'a') != 2 || head(l, 1) != 3 ||
        typed(N::early, 1) != 6)
        return 1;
    if (counted<5>(c) != 5 || later(x, 1) != 4)
        return 2;
    return 0;
}
