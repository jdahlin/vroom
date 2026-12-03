// [over.match.class.deduct]/1.2: the copy deduction candidate deduces the
// class of a lone argument that is an object of the template's own
// specialization, whatever names it: a local variable, a member, a call's
// result (LLVM's ArrayRef(FC.Checksum), ArrayRef(AR1), std::tuple from
// make_tuple)
template <class T> struct Ref {
    const T *data;
    unsigned long length;
    Ref() : data(nullptr), length(0) {}
    Ref(const T *d, unsigned long n) : data(d), length(n) {}
    template <unsigned long N> Ref(const T (&a)[N]) : data(a), length(N) {}
};
template <class T> Ref(const Ref<T> &) -> Ref<T>;
template <class T> Ref(Ref<T> &) -> Ref<T>;

template <class T> struct Box {
    T value;
    Box(T v) : value(v) {}
};

struct Holder {
    Ref<int> checksum;
};

static Box<int> make()
{
    return Box<int>(41);
}

static int sum(Ref<int> r)
{
    int total = 0;
    for (unsigned long i = 0; i < r.length; i++)
        total += r.data[i];
    return total;
}

int main()
{
    static const int values[] = {1, 2, 3, 4};
    Ref<int> local(values);
    Holder h = {local};
    auto a = Ref(local);
    auto b = Ref(h.checksum);
    const Ref<int> &c = Ref(local);
    auto d = Box(make());
    static_assert(__is_same(decltype(a), Ref<int>), "");
    static_assert(__is_same(decltype(b), Ref<int>), "");
    static_assert(__is_same(decltype(d), Box<int>), "");
    if (sum(a) != 10 || sum(b) != 10 || sum(c) != 10 || d.value != 41)
        return 1;
    return 0;
}
