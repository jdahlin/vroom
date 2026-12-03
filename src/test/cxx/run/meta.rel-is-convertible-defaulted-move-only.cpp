/* [meta.rel]/4, [over.ics.rank]/3.2.3, [class.copy.ctor]/10: a class whose
   move constructor is defaulted (trivial: no entity) and whose copy
   constructor is deleted is convertible to itself from an rvalue, so a
   converting constructor template taking it by forwarding reference is
   viable (LLVM's Expected<MoveOnlyBox>) */
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> {
    using type = T;
};

struct MoveOnly {
    int b;
    explicit MoveOnly(int i) : b(i) {}
    MoveOnly() = default;
    MoveOnly(MoveOnly &&) = default;
    MoveOnly &operator=(MoveOnly &&) = default;
    MoveOnly(const MoveOnly &) = delete;
    MoveOnly &operator=(const MoveOnly &) = delete;
};
struct NoMove {
    NoMove(const NoMove &) = delete;
};
static_assert(__is_convertible(MoveOnly, MoveOnly), "");
static_assert(!__is_convertible(NoMove, NoMove), "");
static_assert(!__is_convertible(const MoveOnly &, MoveOnly), "");

template <class T> struct Ex {
    T v;
    template <class O>
    Ex(O &&val, typename enable_if<__is_convertible(O, T)>::type * = nullptr)
        : v(static_cast<O &&>(val))
    {
    }
    Ex(Ex &&) = default;
};

Ex<MoveOnly> make(int i)
{
    return MoveOnly(i);
}

int main()
{
    auto lam = [](int i) -> Ex<MoveOnly> { return MoveOnly(i); };
    Ex<MoveOnly> a = make(4);
    Ex<MoveOnly> b = lam(5);
    if (a.v.b != 4 || b.v.b != 5)
        return 1;
    return 0;
}
