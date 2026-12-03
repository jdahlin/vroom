// [over.match.class.deduct]/1, [over.match.best]/2, [temp.func.order]: the
// copy deduction candidate against guides that are no candidates for the
// argument: a guide of a non-const reference to T is less specialized than
// the copy candidate, and a guide taking a specialization of another class
// template is not viable for an object that is not one
// (LLVM's MutableArrayRef(x) beside MutableArrayRef(T &),
// MutableArrayRef(SmallVectorImpl<T> &), MutableArrayRef(std::vector<T> &))
template <class T> struct Vec {
    T *data;
    unsigned long length;
    Vec(T *d, unsigned long n) : data(d), length(n) {}
};
template <class T> struct Other {
    T *p;
};
template <class T> struct Mut {
    T *data;
    unsigned long length;
    Mut() : data(nullptr), length(0) {}
    Mut(T &one) : data(&one), length(1) {}
    Mut(T *d, unsigned long n) : data(d), length(n) {}
    Mut(Vec<T> &v) : data(v.data), length(v.length) {}
    Mut(Other<T> &o) : data(o.p), length(1) {}
};
template <class T> Mut(T &) -> Mut<T>;
template <class T> Mut(T *, unsigned long) -> Mut<T>;
template <class T> Mut(Vec<T> &) -> Mut<T>;
template <class T> Mut(Other<T> &) -> Mut<T>;

static int total(Mut<int> m)
{
    int sum = 0;
    for (unsigned long i = 0; i < m.length; i++)
        sum += m.data[i];
    return sum;
}

static int by_object(Mut<int> x, const Mut<int> cx)
{
    auto a = Mut(x);
    auto b = Mut(cx);
    static_assert(__is_same(decltype(a), Mut<int>), "");
    static_assert(__is_same(decltype(b), Mut<int>), "");
    return total(a) + total(b);
}

int main()
{
    int values[] = {1, 2, 3};
    Mut<int> m(values, 3);
    Vec<int> v(values, 3);
    Other<int> o = {values};
    auto fromvec = Mut(v);
    auto fromother = Mut(o);
    static_assert(__is_same(decltype(fromvec), Mut<int>), "");
    static_assert(__is_same(decltype(fromother), Mut<int>), "");
    if (by_object(m, m) != 12 || total(fromvec) != 6 || total(fromother) != 1)
        return 1;
    return 0;
}
