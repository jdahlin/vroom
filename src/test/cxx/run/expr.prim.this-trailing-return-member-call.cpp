// [expr.prim.this]/2: this may appear after the cv-qualifier-seq of a
// non-static member function's declarator, and a member function named in
// its trailing-return-type is called on (*this) ([class.mfct.non-static]/2):
// V8's base::Hasher::AddRange.
template <class T> T *first(T (&a)[3]) { return a; }
template <class T> T *last(T (&a)[3]) { return a + 3; }

struct hasher {
    int total = 0;
    int one(int) { return total + 1; }
    template <class It> hasher &add_range(It from, It to)
    {
        for (; from != to; ++from)
            total += *from;
        return *this;
    }
    template <class C>
    auto add_range(C &c) -> decltype(add_range(first(c), last(c)))
    {
        return add_range(first(c), last(c));
    }
    auto plain() -> decltype(one(1)) { return one(1); }
    template <class T> auto templated(T t) -> decltype(one(t)) { return one(t); }
};

int main()
{
    hasher h;
    int a[3] = {1, 2, 3};
    if (h.add_range(a).total != 6)
        return 1;
    if (h.plain() != 7 || h.templated(0) != 7)
        return 2;
    return 0;
}
