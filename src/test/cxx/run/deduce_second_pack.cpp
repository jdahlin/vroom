/* [temp.deduct.call]/1: a function parameter pack deduces the template
   parameter pack its pattern names, not the first one ([temp.variadic]/5) */
template <class... T> struct label {
    int seen = 0;
    void add(T... v) { seen = (0 + ... + static_cast<int>(v)); }
};

struct assembler {
    void go(label<> *) {}
    template <class... T, class... A> void go(label<T...> *l, A... a)
    {
        l->add(a...);
    }
};

template <class... T, class... A> int count(label<T...> *, A *...)
{
    return static_cast<int>(sizeof...(T) * 10 + sizeof...(A));
}

int main()
{
    assembler as;
    label<long, long> two;
    as.go(&two, 3, 4);
    if (two.seen != 7)
        return 1;
    int x = 0;
    if (count(&two, &x, &x, &x) != 23)
        return 2;
    if (count(&two) != 20)
        return 3;
    return 0;
}
