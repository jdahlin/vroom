// [temp.deduct.type]/4 note, [temp.deduct.call]/1: a parameter whose
// template-parameters appear only in non-deduced contexts (here the
// expressions of a template-id's arguments, [temp.deduct.type]/5.3) takes
// no part in deduction; its argument converts to it (abseil's
// StreamFormat(const FormatSpec<Args...> &, const Args &...))
template <class A> constexpr int conv()
{
    return static_cast<int>(sizeof(A));
}

template <int... C> struct Spec {
    const char *s;
    Spec(const char *p) : s(p) {}
    int total() const { return (0 + ... + C); }
};

template <class... A> using FS = Spec<conv<A>()...>;

template <class... Args> int stream(const FS<Args...> &f, const Args &...)
{
    return f.total() * 10 + f.s[0] - 'a';
}

template <int C> struct One {
    int v;
    One(int p) : v(p + C) {}
};

template <class A> int one(const One<conv<A>()> &o, A)
{
    return o.v;
}

int main()
{
    if (stream("a") != 0)
        return 1;
    if (stream("b", 1u) != 41)
        return 2;
    if (stream("c", 'x', 2.0, 3) != 132)
        return 3;
    if (one(100, 2LL) != 108)
        return 4;
    return 0;
}
