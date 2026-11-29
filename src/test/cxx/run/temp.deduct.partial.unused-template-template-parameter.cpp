// [temp.deduct.partial]/12, /11: a template template parameter that no
// function parameter names takes no part in partial ordering, and the
// template without the trailing pack is the more specialized one
// (partition_alloc's ClampMathOp<M>).
template <class T, class U, class V> struct Add {};

template <template <class, class, class> class M, class L, class R>
int Op(L lhs, R rhs)
{
    return static_cast<int>(lhs) + static_cast<int>(rhs);
}

template <template <class, class, class> class M, class L, class R,
          class... Args>
int Op(L lhs, R rhs, Args... args)
{
    return 100 + Op<M>(Op<M>(lhs, rhs), args...);
}

int main()
{
    return Op<Add>(1, 2L) - 3 + Op<Add>(1, 2, 3) - 106;
}
