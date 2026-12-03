// [over.match.class.deduct]/1, [over.match.best]/2: a lone argument of the
// template's own specialization, for a template with deduction guides that
// are as specialized as the copy deduction candidate (LLVM's
// ArrayRef(Srcs) for an ArrayRef parameter): the guides take it by
// reference to the specialization, which deduces the argument's own class
template <class T> struct Ref {
    const T *data;
    unsigned long length;
    Ref() : data(nullptr), length(0) {}
    Ref(const T &one) : data(&one), length(1) {}
    Ref(const T *d, unsigned long n) : data(d), length(n) {}
    template <unsigned long N> Ref(const T (&a)[N]) : data(a), length(N) {}
    Ref drop_front(unsigned long n) const
    {
        return Ref(data + n, length - n);
    }
};
template <class T> Ref(const T &) -> Ref<T>;
template <class T> Ref(const T *, unsigned long) -> Ref<T>;
template <class T> Ref(const Ref<T> &) -> Ref<T>;
template <class T> Ref(Ref<T> &) -> Ref<T>;
template <class T, unsigned long N> Ref(const T (&)[N]) -> Ref<T>;

static int sum(Ref<int> r)
{
    int total = 0;
    for (unsigned long i = 0; i < r.length; i++)
        total += r.data[i];
    return total;
}

static Ref<int> from_lvalue(Ref<int> srcs)
{
    auto a = Ref(srcs).drop_front(2);
    static_assert(__is_same(decltype(a), Ref<int>), "");
    return a;
}

static Ref<int> from_const(const Ref<int> srcs)
{
    auto b = Ref(srcs).drop_front(1);
    static_assert(__is_same(decltype(b), Ref<int>), "");
    return b;
}

static Ref<int> from_prvalue(Ref<int> srcs)
{
    auto c = Ref(srcs.drop_front(3));
    static_assert(__is_same(decltype(c), Ref<int>), "");
    return c;
}

int main()
{
    int values[] = {1, 2, 3, 4};
    Ref<int> srcs(values);
    if (sum(from_lvalue(srcs)) != 7 || sum(from_const(srcs)) != 9 ||
        sum(from_prvalue(srcs)) != 4)
        return 1;
    return 0;
}
