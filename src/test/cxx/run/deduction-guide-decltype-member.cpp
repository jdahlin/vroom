// [over.match.class.deduct]/1, [class.access]/4: a constructor's parameter is of a member typedef that is a decltype
template <class T> T make();
template <class I, class S = I> class Range
{
    struct Hidden {
        using Difference = decltype(make<S>() - make<I>());
    };
    using Size = decltype(make<S>() - make<I>());
    using Named = decltype(typename Hidden::Difference());

  public:
    Range(I i, S s) : first(i), last(s), size(0)
    {
    }
    Range(I i, S s, Size n) : first(i), last(s), size(n)
    {
    }
    Range(I i, S s, Size n, Named more) : first(i), last(s), size(n + more)
    {
    }
    I first;
    S last;
    Size size;
};

int main()
{
    int a[3] = {1, 2, 3};
    Range two(a, a + 3);
    Range three(a, a + 3, 3);
    Range four(a, a + 3, 3, 1);
    static_assert(__is_same(decltype(three), Range<int *, int *>));
    return two.last - two.first == 3 && three.size == 3 && four.size == 4 ? 0 : 1;
}
