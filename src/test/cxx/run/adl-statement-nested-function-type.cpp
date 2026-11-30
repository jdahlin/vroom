// [basic.lookup.argdep]/2, [stmt.ambig]: a statement f(x); whose f no
// unqualified lookup finds is a call that argument-dependent lookup binds;
// x's type is a function type whose parameters are one type twice, nested
// 22 deep, which each walk of its parameters takes in linear time.
namespace inner
{
struct Tag {};
int find_me(...) { return 7; }
} // namespace inner

template <int N> struct FnChain {
    using type = void (*)(typename FnChain<N - 1>::type,
                          typename FnChain<N - 1>::type);
};
template <> struct FnChain<0> {
    using type = void (*)(inner::Tag);
};

static int result;

void huge_fn(FnChain<22>::type fn)
{
    find_me(fn);
    result = find_me(fn);
}

int main()
{
    huge_fn(nullptr);
    if (result != 7)
        return 1;
    return 0;
}
