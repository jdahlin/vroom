/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.names]/7: a dependent constrained alias's check kept with
   the member or statement that instantiation visits: none of an unused
   body or a discarded statement is checked */
template <class T> concept Small = sizeof(T) <= 4;
template <Small T> using S = T;
template <class T> struct W {
    S<T> member;
    void unused() { S<T *> p; }
};
template <class T> struct Lazy {
    void unused() { S<T> x; }
    int used() { return 1; }
};
template <class T> int size(T)
{
    if constexpr (sizeof(T) <= 4)
        return sizeof(S<T>);
    else
        return 0;
}
template <class T> int chain(T)
{
    if constexpr (sizeof(T) > 4)
        return 8;
    else if constexpr (sizeof(S<T>) == 4)
        return 4;
    else
        return 1;
}
/* (of the enclosing template's parameter alone) */
template <class T> struct Outer {
    template <class U>
        requires(sizeof(T) == 1)
    using A = U;
    A<int> i;
};
Outer<char> outer;
int main()
{
    W<int> w{1};
    Lazy<long> lazy;
    return !(w.member + lazy.used() + size(1) + size(1L) + chain(1) +
                 chain('a') + chain(1L) ==
             1 + 1 + 4 + 0 + 4 + 1 + 8);
}
