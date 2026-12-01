// [abi:expressions]: `T{}` in a trailing decltype return type mangles as
// `tl <type> E`.

struct F {
    int operator()(int x) { return x; }
};

template <typename Func> auto delegate(int x) -> decltype(Func{}(x))
{
    return Func{}(x);
}

int caller() { return delegate<F>(1); }
