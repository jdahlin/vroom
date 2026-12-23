/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.names]/2 (C++20), [basic.lookup.argdep]: a name no lookup finds,
   followed by a template-argument-list and a call, names a function
   template that argument-dependent lookup finds: a statement that begins
   with it is an expression, no declaration */
namespace N
{
struct S {
    int v = 0;
};
int seen;
template <int K> int add(S)
{
    seen = seen * 10 + K;
    return K;
}
template <class T> int convert(S, T t)
{
    seen = seen * 10 + static_cast<int>(t);
    return 0;
}
} // namespace N

static int friends_seen;
template <class T> struct Holder {
    template <int K> friend void bump(Holder)
    {
        friends_seen += K;
    }
    template <int K> requires (K > 0) friend void more(Holder)
        requires (sizeof(T) > K)
    {
        friends_seen += 10 * K;
    }
};

template <class T> static int dependent(T t)
{
    add<6>(t);
    return add<7>(t);
}

int main()
{
    N::S s;
    Holder<int> h;
    add<1>(s);
    convert<int>(s, 2.5);
    for (add<3>(s); N::seen < 1000; add<9>(s))
        if (N::seen != 123)
            return 1;
    if (N::seen != 1239)
        return 2;
    bump<1>(h);
    bump<2>(h), bump<3>(h);
    more<1>(h);
    if (friends_seen != 16)
        return 3;
    N::seen = 0;
    int v = add<4>(s) + add<5>(s);
    if (v != 9)
        return 4;
    N::seen = 0;
    if (dependent(s) != 7 || N::seen != 67)
        return 5;
    return 0;
}
