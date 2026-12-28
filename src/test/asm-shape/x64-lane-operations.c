/* The elementwise builtins that x86 has one instruction for are that instruction in C too: as the
 * vector operations they stand for they were 6 to 60 instructions, too many to be inlined
 * (streamvbyte's encoder called one a block), and an intrinsic without a rule was a pasted copy of
 * clang's code with its operands in memory (simdjson: 54 vpalignr, 52 lzcnt).
 *
 * TARGET: x86_64-linux-gnu
 * WITH: min_bytes: ^pminub$
 * WITHOUT: min_bytes: pcmpgt|pxor
 * WITH: add_bytes: ^paddsb$
 * WITHOUT: add_bytes: pxor|sar|pand
 * WITH: sub_words: ^psubusw$
 * WITHOUT: sub_words: pcmpgt|pand
 * WITH: min_dwords: ^pminsd$
 * WITHOUT: min_dwords: pcmpgt|pand
 * WITH: max_unsigned: ^pmaxud$
 * WITHOUT: max_unsigned: pcmpgt|pxor
 * WITH: sub_wide: ^vpsubusb$
 * WITHOUT: sub_wide: vpcmpgt|vpand|vinsert
 * WITH: rotated: ^vpalignr$
 * WITHOUT: rotated: ^(push|lea|\.byte)
 * WITH: leading: ^lzcnt
 * WITHOUT: leading: ^(push|lea|\.byte)
 * WITH: low_bits: ^bzhi
 * WITHOUT: low_bits: ^(push|lea|\.byte)
 */
typedef unsigned char u8x16 __attribute__((vector_size(16)));
typedef signed char s8x16 __attribute__((vector_size(16)));
typedef unsigned short u16x8 __attribute__((vector_size(16)));
typedef int s32x4 __attribute__((vector_size(16)));
typedef unsigned u32x4 __attribute__((vector_size(16)));
typedef unsigned char u8x32 __attribute__((vector_size(32)));
typedef char v32qi __attribute__((vector_size(32)));

u8x16 min_bytes(u8x16 a, u8x16 b)
{
    return __builtin_elementwise_min(a, b);
}
s8x16 add_bytes(s8x16 a, s8x16 b)
{
    return __builtin_elementwise_add_sat(a, b);
}
u16x8 sub_words(u16x8 a, u16x8 b)
{
    return __builtin_elementwise_sub_sat(a, b);
}
__attribute__((target("sse4.1"))) s32x4 min_dwords(s32x4 a, s32x4 b)
{
    return __builtin_elementwise_min(a, b);
}
__attribute__((target("sse4.1"))) u32x4 max_unsigned(u32x4 a, u32x4 b)
{
    return __builtin_elementwise_max(a, b);
}
__attribute__((target("avx2"))) u8x32 sub_wide(u8x32 a, u8x32 b)
{
    return __builtin_elementwise_sub_sat(a, b);
}
__attribute__((target("avx2"))) v32qi rotated(v32qi a, v32qi b)
{
    return __builtin_ia32_palignr256(a, b, 15);
}
__attribute__((target("lzcnt"))) unsigned long long
leading(unsigned long long x)
{
    return __builtin_ia32_lzcnt_u64(x);
}
__attribute__((target("bmi2"))) unsigned long long low_bits(unsigned long long x)
{
    return __builtin_ia32_bzhi_di(x, 7);
}
