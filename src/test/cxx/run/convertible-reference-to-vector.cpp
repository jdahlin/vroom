// [meta.rel], [ext:gnu_vector_size]: is_convertible of a reference to a GNU
// vector converts as the vector does (libc++'s std::optional<__m128i> = v)
typedef long long V __attribute__((vector_size(16)));
typedef int E __attribute__((ext_vector_type(4)));
static_assert(__is_convertible(V, V), "");
static_assert(__is_convertible(V &, V), "");
static_assert(__is_convertible(const V &, V), "");
static_assert(__is_convertible(V &&, V), "");
static_assert(__is_convertible(E &, E), "");
static_assert(!__is_convertible(int &, V), "");
static_assert(!__is_convertible(long long &, V), "");
template <bool B, class T> struct EnableIf {};
template <class T> struct EnableIf<true, T> {
    typedef T type;
};
template <class T> struct Box {
    template <class U = T,
              typename EnableIf<__is_constructible(T, U) && __is_convertible(U, T), int>::type = 0>
    Box(U &&u) : value(u) {}
    T value;
};
int main()
{
    V a = {1, 2};
    Box<V> b = a;
    if (b.value[0] != 1 || b.value[1] != 2)
        return 1;
    return 0;
}
