// [temp.dep.type] typename P::template X<args> in a function template's
// return type with non-type arguments written (dragonbox's
// impl<...>::compute_nearest: decimal_exponent_type<FormatTraits,
// int_least32_t(min_(-max_k, min_k)), ...>): [abi:mangle.template-arg] each
// value an <expr-primary> or X <expression> E, a call of a function none of
// whose operands depends its resolved L _Z <encoding> E, as clang.
constexpr int min_(int a, int b)
{
    if (a < b)
        return a;
    return b;
}
template <class S, class E, bool B> struct fp {
    S s;
    E e;
};
struct Pol {
    template <class F, int lo, int hi> using exp_type = int;
    template <int lo> using exp_v = long;
};
struct Sign {
    static constexpr bool has = true;
};
template <class F> struct impl {
    static constexpr int max_k = 5, min_k = -3;
    template <class P>
    using exp_t = typename P::template exp_type<F, int(min_(-max_k, min_k)),
                                                int(max_k + 1)>;
    template <class SP, class P> using ret = fp<unsigned, exp_t<P>, SP::has>;
    template <class SP, class P> static ret<SP, P> compute(int x)
    {
        return {unsigned(x), 1};
    }
    template <class P>
    static fp<unsigned, typename P::template exp_v<1>, true> one(int x)
    {
        return {unsigned(x), 2};
    }
    template <class P>
    static fp<unsigned, typename P::template exp_v<max_k>, true> named(int x)
    {
        return {unsigned(x), 3};
    }
};

int main()
{
    return impl<float>::compute<Sign, Pol>(2).s +
           impl<float>::one<Pol>(1).e + impl<double>::named<Pol>(0).e - 7;
}
