/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.spec]/4, [temp.type]/1: template-ids with equivalent arguments
   name one specialization, however they are reached: by argument-dependent
   lookup from a template or not, by ordinary or qualified lookup, with the
   arguments of another type or left to defaults.  Each is defined once, its
   static locals are one and its address is one */
namespace N
{
struct S {};
template <int K> struct Box {};
enum E { one = 1 };

template <int K> int f(S)
{
    static int n;
    return ++n;
}
template <int K, int L = 2> int two(S)
{
    static int n;
    return ++n;
}
template <int K> int boxed(S, Box<K>)
{
    static int n;
    return ++n;
}
/* [temp.deduct]/2: the arguments are converted for each template's own
   parameters */
template <long L> int wide(S)
{
    static int n;
    return ++n;
}
template <char C> int wide(int)
{
    static int n;
    return ++n;
}
template <bool B> int flag(S)
{
    static int n;
    return ++n;
}
template <E e> int enumerated(S)
{
    static int n;
    return ++n;
}
template <class T, T V> int typed(S)
{
    static int n;
    return ++n;
}
template <int... K> int pack(S)
{
    static int n;
    return ++n;
}
template <class T, int K> int mixed(S)
{
    static int n;
    return ++n;
}
template <int K> int peek(S);
template <int K> int variable;
template <int K> struct Counter {
    static int n;
    static int next()
    {
        return ++n;
    }
};
template <int K> int Counter<K>::n;
} // namespace N

class Guarded
{
    friend int N::peek<1>(N::S);
};
struct Friendly {
    template <int K> friend int friendly(Friendly)
    {
        static int n;
        return ++n;
    }
};
namespace N
{
template <int K> int peek(S)
{
    static int n;
    return ++n;
}
} // namespace N

template <class T> static int dependent(T t)
{
    int got = f<1>(t);
    got += two<1>(t);
    got += boxed<1>(t, N::Box<1>());
    got += wide<'a'>(t);
    got += flag<1>(t);
    got += enumerated<N::one>(t);
    got += typed<char, 97>(t);
    got += pack<'a', 2>(t);
    got += mixed<int, 'a'>(t);
    got += peek<1>(t);
    got += N::f<'a'>(t);
    got += (&N::f<'a'>)(t);
    return got;
}

template <int K> struct Named {
    template <class T> static int call(T t)
    {
        return f<K>(t);
    }
};

template <class T> static int sized(T t)
{
    return f<sizeof(T)>(t);
}

template <class T> static int friends(T t)
{
    return friendly<'a'>(t);
}

int main()
{
    N::S s;
    int first = f<1>(s) + N::two<1, 2>(s) + boxed<1>(s, N::Box<1>()) +
                wide<97>(s) + flag<true>(s) + enumerated<N::one>(s) +
                typed<char, 'a'>(s) + pack<97, 2>(s) + mixed<int, 97>(s) +
                N::peek<1>(s) + f<97>(s) + f<'a'>(s);
    if (first != 13)
        return 1;
    /* (each of the twelve ran once, f<97> twice) */
    if (dependent(s) != 2 * 10 + 3 + 4)
        return 2;
    if (Named<1>::call(s) != 3 || sized(s) != 4 || N::f<1u>(s) != 5)
        return 3;
    using N::f;
    int (*by_name)(N::S) = &f<97>;
    int (*by_qualified)(N::S) = &N::f<'a'>;
    if (by_name != by_qualified)
        return 4;
    N::Counter<'a'> c;
    N::variable<97> = 1;
    if (N::Counter<97>::next() != 1 || c.next() != 2 ||
        ++N::variable<'a'> != 2)
        return 5;
    Friendly x;
    if (friendly<97>(x) != 1 || friends(x) != 2)
        return 6;
    return 0;
}
