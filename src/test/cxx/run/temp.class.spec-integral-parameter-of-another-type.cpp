//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
// [temp.class.spec]: a partial specialization whose non-type parameter has
// another integral type than the primary's.  Matching converts the use's
// value as a converted constant expression would ([expr.const]/10: no
// narrowing; to bool, 0 or 1), as clang does.
template <long>
struct L {
    static constexpr int k = 0;
};
template <int N>
struct L<N> {
    static constexpr int k = N;
};
static_assert(L<3>::k == 3);
static_assert(L<-4>::k == -4);
static_assert(L<(1L << 40)>::k == 0);

template <typename, int, bool>
struct S {
    static constexpr int k = 0;
};
template <typename T, int B>
struct S<T, 32, B> {
    static constexpr int k = 1 + B;
};
static_assert(S<int, 32, true>::k == 2);
static_assert(S<int, 31, true>::k == 0);

template <unsigned char>
struct U {
    static constexpr int k = 0;
};
template <bool B>
struct U<B> {
    static constexpr int k = 1;
};

int main()
{
    if (L<3>::k + L<(1L << 40)>::k + S<char, 32, false>::k != 4)
        return 1;
    if (U<1>::k != 1 || U<2>::k != 0)
        return 2;
    return 0;
}
