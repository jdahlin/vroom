// [ext:clang_builtin_functions] bit counts of values known only at run time,
// zero included where it is defined; x86-64 has neither a defined bsr of
// zero nor, without -mpopcnt, a population count instruction.
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);

void counts(unsigned u, unsigned long long w)
{
    if (u)
        printf("%d %d ", __builtin_clz(u), __builtin_ctz(u));
    if (w) {
        /* (long is 32 bits here: clzl and ctzl of a w whose low half is zero are undefined) */
        int long_zeros = 0, long_trailing = 0;
        if (static_cast<unsigned long>(w)) {
            long_zeros = __builtin_clzl(w);
            long_trailing = __builtin_ctzl(w);
        }
        printf("%d %d %d %d ", __builtin_clzll(w), __builtin_ctzll(w),
               long_zeros, long_trailing);
    }
    printf("%d %d %d %d\n", __builtin_popcount(u), __builtin_popcountll(w),
           __builtin_parity(u), __builtin_parityll(w));
}

template <class T> void standard(T x)
{
    printf("%u %u %u %u ", unsigned(__builtin_stdc_leading_zeros(x)),
           unsigned(__builtin_stdc_leading_ones(x)),
           unsigned(__builtin_stdc_trailing_zeros(x)),
           unsigned(__builtin_stdc_trailing_ones(x)));
    printf("%u %u %u %u ", unsigned(__builtin_stdc_first_leading_zero(x)),
           unsigned(__builtin_stdc_first_leading_one(x)),
           unsigned(__builtin_stdc_first_trailing_zero(x)),
           unsigned(__builtin_stdc_first_trailing_one(x)));
    printf("%u %u %u %u ", unsigned(__builtin_stdc_count_zeros(x)),
           unsigned(__builtin_stdc_count_ones(x)),
           unsigned(__builtin_stdc_has_single_bit(x)),
           unsigned(__builtin_stdc_bit_width(x)));
    printf("%llu %llu %d %d %d\n",
           static_cast<unsigned long long>(__builtin_stdc_bit_floor(x)),
           static_cast<unsigned long long>(__builtin_stdc_bit_ceil(x)),
           __builtin_popcountg(x), __builtin_clzg(x, -1),
           __builtin_ctzg(x, -1));
}

int main()
{
    volatile unsigned long long values[] = {
        0,    1,          2,
        3,    5,          0x80,
        0xff, 0x80000000, 0xffffffff,
        1ull << 63,       0x123456789abcdef0ull,
        ~0ull};
    for (unsigned long long v : values) {
        counts(static_cast<unsigned>(v), v);
        standard(static_cast<unsigned char>(v));
        standard(static_cast<unsigned short>(v));
        standard(static_cast<unsigned>(v));
        standard(static_cast<unsigned long long>(v));
    }
}
