// [impl.clang] C23's functions of bits (C23 7.18) are functions made of their
// text (frontend/builtin-bodies.h): in templates, where an argument of a wrong
// type is no error but no function, in constant expressions, of a bit-field and
// a volatile object, and with an argument evaluated once.
template <class T>
constexpr bool takes = requires(T x) { __builtin_stdc_bit_width(x); };
static_assert(takes<unsigned> && takes<unsigned char>);
static_assert(takes<unsigned __int128> && takes<unsigned _BitInt(37)>);
static_assert(!takes<int> && !takes<bool> && !takes<float> && !takes<void *>);
enum E : unsigned { none };
static_assert(!takes<E>);

template <class T>
constexpr auto up(T x) -> decltype(__builtin_stdc_bit_ceil(x))
{
    return __builtin_stdc_bit_ceil(x);
}
static_assert(up(static_cast<unsigned short>(300)) == 512);
static_assert(__is_same(decltype(up(static_cast<unsigned char>(1))),
                        unsigned char));
static_assert(__builtin_stdc_bit_floor(
                  static_cast<unsigned _BitInt(37)>(0x1fffffffff)) ==
              1ULL << 36);

template <int N>
struct Array {
    int a[N];
};
static_assert(sizeof(Array<__builtin_stdc_count_ones(7U)>) == 3 * sizeof(int));

struct Fields {
    unsigned bits : 5;
    volatile unsigned held;
};

namespace inside
{
unsigned zeros(unsigned x)
{
    return ::__builtin_stdc_count_zeros(x);
}
} // namespace inside

int main()
{
    Fields fields = {21, 9};
    if (__builtin_stdc_count_ones(fields.bits) != 3 ||
        __builtin_stdc_bit_width(fields.held) != 4)
        return 1;
    unsigned x = 0;
    if (__builtin_stdc_trailing_zeros(x++) != 32 || x != 1)
        return 2;
    if (inside::zeros(x) != 31)
        return 3;
    const unsigned &same = x;
    if (!__builtin_stdc_has_single_bit(same))
        return 4;
    return 0;
}
