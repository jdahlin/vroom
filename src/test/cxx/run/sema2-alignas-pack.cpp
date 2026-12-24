/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.variadic]/5, [dcl.align]/1: an alignment-specifier that is a pack
   expansion; and structured bindings of a vector's lanes and of a complex
   value's parts */
template <class... T> struct alignas(T...) Storage {
    char bytes[1];
};
static_assert(alignof(Storage<char, int, double>) == 8);
static_assert(alignof(Storage<char, short>) == 2);
template <int... N> struct Values {
    alignas(N...) char c;
};
static_assert(alignof(Values<2, 16, 4>) == 16);
template <class... T> struct Outer {
    template <class U> struct Inner {
        alignas(T...) char c;
        U u;
    };
};
static_assert(alignof(Outer<int, long long>::Inner<char>) == 8);

template <class... T> __UINTPTR_TYPE__ local()
{
    alignas(T...) char c = 1;
    return reinterpret_cast<__UINTPTR_TYPE__>(&c) % alignof(long double) + (c - 1);
}

typedef float V __attribute__((ext_vector_type(4)));

int main()
{
    if (local<char, long double>())
        return 1;
    V v = {1, 2, 3, 4};
    auto &[a, b, c, d] = v;
    b = 7;
    if (a != 1 || v[1] != 7 || c + d != 7)
        return 2;
    _Complex double z = __builtin_complex(1.5, 2.5);
    auto &[re, im] = z;
    im = 4;
    if (re != 1.5 || __imag__ z != 4)
        return 3;
    short short s = 5;
    unsigned unsigned u = 6;
    return s + u - 11;
}
