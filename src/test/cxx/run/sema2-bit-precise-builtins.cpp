/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_bit_int]: the bit builtins of a _BitInt take its own width,
   not its holder's, at run time and in constant evaluation */

template <class T> __attribute__((noinline)) T hidden(T value)
{
    return value;
}

/* 0 where every answer of the operands of `Width` bits is right */
template <int Width> constexpr int wrong(unsigned _BitInt(Width) one)
{
    using U = unsigned _BitInt(Width);
    U none = one ^ one;
    U all = ~none;
    U top = one << (Width - 1);
    if (__builtin_stdc_count_zeros(one) != Width - 1 ||
        __builtin_stdc_count_ones(all) != Width)
        return 1;
    if (__builtin_stdc_leading_zeros(one) != Width - 1 ||
        __builtin_stdc_leading_zeros(none) != Width ||
        __builtin_stdc_leading_ones(all) != Width)
        return 2;
    if (__builtin_stdc_trailing_zeros(none) != Width ||
        __builtin_stdc_trailing_ones(all) != Width ||
        __builtin_stdc_trailing_ones(none) != 0)
        return 3;
    if (__builtin_stdc_first_leading_zero(all) != 0 ||
        __builtin_stdc_first_leading_one(one) != Width ||
        __builtin_stdc_first_trailing_zero(all) != 0 ||
        __builtin_stdc_first_leading_zero(top) != 2)
        return 4;
    if (__builtin_stdc_bit_width(all) != Width ||
        __builtin_stdc_has_single_bit(top) != 1 ||
        __builtin_stdc_bit_floor(all) != top)
        return 5;
    if (__builtin_stdc_bit_ceil(top) != top ||
        __builtin_stdc_bit_ceil(all) != none)
        return 6;
    if (__builtin_clzg(one) != Width - 1 || __builtin_clzg(none, 77) != 77 ||
        __builtin_ctzg(top) != Width - 1 || __builtin_ctzg(none, 77) != 77 ||
        __builtin_popcountg(all) != Width)
        return 7;
    if (__builtin_bitreverseg(one) != top || __builtin_bitreverseg(top) != one)
        return 8;
    if (__builtin_align_up(all, 16) != none ||
        __builtin_align_down(all, 16) != (all ^ U(15)) ||
        __builtin_is_aligned(top, 16) != true)
        return 9;
    if (__builtin_stdc_rotate_left(top, 1u) != one ||
        __builtin_stdc_rotate_right(one, 1u) != top ||
        __builtin_stdc_rotate_left(one, -1) != top ||
        __builtin_stdc_rotate_left(one, unsigned(Width) + 1u) != U(2) ||
        __builtin_stdc_rotate_right(top, __int128(Width) - 1) != one << 0)
        return 10;
    return 0;
}

/* a signed one: reversed and aligned within its width, the result
   extended */
constexpr int wrong_signed(signed _BitInt(65) one)
{
    signed _BitInt(65) least = __builtin_bitreverseg(one);
    if (least >= 0 || __builtin_bitreverseg(least) != one)
        return 1;
    if (__builtin_align_up(-one, 16) != 0 ||
        __builtin_align_down(-one, 16) != -16)
        return 2;
    return 0;
}

int main()
{
    static_assert(wrong_signed(1) == 0);
    if (int failed = wrong_signed(hidden<signed _BitInt(65)>(1)))
        return 100 + failed;
    static_assert(wrong<7>(1) == 0);
    static_assert(wrong<33>(1) == 0);
    static_assert(wrong<65>(1) == 0);
    static_assert(wrong<127>(1) == 0);
    static_assert(wrong<128>(1) == 0);
    if (int failed = wrong<7>(hidden<unsigned _BitInt(7)>(1)))
        return failed;
    if (int failed = wrong<33>(hidden<unsigned _BitInt(33)>(1)))
        return 20 + failed;
    if (int failed = wrong<65>(hidden<unsigned _BitInt(65)>(1)))
        return 40 + failed;
    if (int failed = wrong<127>(hidden<unsigned _BitInt(127)>(1)))
        return 60 + failed;
    if (int failed = wrong<128>(hidden<unsigned _BitInt(128)>(1)))
        return 80 + failed;
    using V = unsigned _BitInt(80);
    V byte = hidden<V>(1);
    constexpr V swapped = __builtin_bswapg(V(1));
    static_assert(swapped >> 72 == 1);
    return __builtin_bswapg(byte) != swapped;
}
