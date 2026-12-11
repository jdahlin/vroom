/* [ext:gnu_library_builtins] C23's <stdbit.h> counts as clang spells them:
   __builtin_stdc_count_ones and __builtin_stdc_trailing_zeros fold in
   constant expressions (the zero value's trailing zeros are the width). */
static_assert(__builtin_stdc_count_ones(7u) == 3u, "");
static_assert(__builtin_stdc_count_ones(0xffffffffffffffffull) == 64u, "");
static_assert(__builtin_stdc_trailing_zeros(8u) == 3u, "");
static_assert(__builtin_stdc_trailing_zeros(0u) == 32u, "");
static_assert(__builtin_stdc_trailing_zeros((unsigned char)0) == 8u, "");

/* a 128-bit result keeps all its bits: rotations, bit_ceil and align_up
   of unsigned __int128 */
typedef unsigned __int128 UInt128;
static_assert(__builtin_stdc_rotate_left((UInt128)3, 127) == (((UInt128)1 << 127) | 1),
              "");
static_assert(__builtin_stdc_rotate_right((UInt128)1 << 100, 0) >> 100 == 1, "");
static_assert(__builtin_stdc_bit_ceil(((UInt128)1 << 100) + 1) == (UInt128)1 << 101,
              "");
static_assert(__builtin_align_up(((UInt128)1 << 100) + 1, 16) ==
                  ((UInt128)1 << 100) + 16,
              "");

/* (a call with a run-time operand is not lowered yet: not-compiled in
   src/test/builtins/consistency-failures.txt) */
int main()
{
    return 0;
}
