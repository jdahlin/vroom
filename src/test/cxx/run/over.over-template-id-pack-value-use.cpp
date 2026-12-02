/* [over.over], [temp.arg.explicit]/9: a function template-id with explicit
   arguments for its pack, named without a call and passed as a value (V8's
   std::apply(impl::PrintFormattedStringToArray<kFormat, kMaxLen, Part<Ts>...>,
   parts_)): the arguments from the pack's position are the pack's. */
template <int N, class... Ts> int sum_sizes(Ts... ts)
{
    return N + static_cast<int>((sizeof(Ts) + ... + 0));
}

template <class F, class A, class B> int call(F f, A a, B b)
{
    return f(a, b);
}

template <class... Ts> struct Holder {
    int run(char c, short s) const
    {
        return call(sum_sizes<100, Ts...>, c, s);
    }
};

int main()
{
    Holder<char, short> h;
    /* sum_sizes<100, char, short>(char, short): 100 + 1 + 2 */
    return h.run('a', 1) == 103 ? 0 : 1;
}
