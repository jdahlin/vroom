// two generic lambdas with an `auto...` pack in one function: the second's
// closure type is E0_ ([abi:closure-types]), else both operator() collided
template <class F> auto apply(F f)
{
    return f(1, 2);
}
template <int K> struct Holder {
    static int run()
    {
        int x = K;
        apply([&](auto... i) { x += (i + ...); });
        apply([&](auto... i) { x -= (i + ...) * 2; });
        return x;
    }
};
int main()
{
    return Holder<3>::run() == 0 ? 3 - 3 : 1;
}
