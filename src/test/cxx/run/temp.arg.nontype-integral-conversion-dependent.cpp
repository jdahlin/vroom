// [temp.arg.nontype]/2: a non-type parameter named as the argument of a
// parameter of another integral type (abseil's Storage<T, I>, V8's
// std::array<char, kMaxLen>): converted at each instantiation.
extern "C" int printf(const char *, ...);

typedef decltype(sizeof 0) size_type;
template <class T, size_type N> struct array {
    T data[N];
};
template <size_type I> struct storage {
    static int get() { return static_cast<int>(I); }
};
template <long long V> struct wide {
    static long long get() { return V; }
};
template <unsigned char C> struct narrow {
    static int get() { return C; }
};

template <int I> struct tuple {
    storage<I> s;
    int get() { return storage<I>::get() + static_cast<int>(sizeof(s)); }
};
template <int N> array<char, N> make()
{
    array<char, N> a{};
    a.data[N - 1] = 'x';
    return a;
}
template <int N> int size(array<char, N> a) { return sizeof a; }
template <short S> long long widen() { return wide<S>::get(); }
template <int N> int narrowed() { return narrow<N>::get(); }
template <int N> struct member {
    array<int, N> values;
    int count();
};
template <int N> int member<N>::count() { return sizeof values / sizeof(int); }

int main()
{
    printf("%d %d\n", tuple<3>().get(), (int)make<4>().data[3]);
    printf("%d %lld %d\n", size<5>(make<5>()), widen<-2>(), narrowed<200>());
    printf("%d\n", member<6>().count());
}
