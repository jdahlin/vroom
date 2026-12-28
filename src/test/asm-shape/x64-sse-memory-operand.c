/* An SSE operation reads its second operand from memory itself when the address is aligned to 16 bytes: a
 * pointer to __m128i promises it (_mm_load_si128), and a table of this file with an index of 16-byte rows shows it.
 *
 * Why: streamvbyte's shuffles loaded each row of their table into a register first, and _mm_load_si128's
 * promise was lost on the way to VIR.
 *
 * TARGET: x86_64-linux-gnu
 * TEXT: row: pshufb\t0\(%r\w+,%r\w+,1\), %xmm0
 * TEXT: pointer: paddd\t0\(%rdi\), %xmm0
 * the same after a mask that is shifted down: one byte of the key
 * WITHOUT: second_byte: and|shr
 *
 * keep, never: no promise, no operand
 * TEXT: unaligned: movups
 * TEXT: packed: movups
 * TEXT: either: movups
 */
typedef long long m128 __attribute__((vector_size(16)));
typedef long long m128_u __attribute__((vector_size(16), aligned(1)));
typedef int int4 __attribute__((vector_size(16)));
typedef char char16 __attribute__((vector_size(16)));
#define SSE __attribute__((target("sse4.1")))

static const unsigned char table[256][16] = {{1, 2, 3}, {4, 5, 6}};
struct __attribute__((packed)) after_a_byte {
    char c;
    m128 v;
};

SSE m128 row(m128 data, unsigned long key)
{
    return (m128)__builtin_ia32_pshufb128((char16)data, (char16) * (const m128_u *)&table[key & 255]);
}
static inline m128 load(const m128 *p)
{
    return *p;
}
static inline int4 sum(int4 x, int4 y)
{
    return x + y;
}
int4 pointer(const m128 *p, int4 x)
{
    return sum(x, (int4)load(p));
}
unsigned long second_byte(unsigned long x, unsigned long y, unsigned long z, unsigned long key)
{
    return (key & 0xff00) >> 8;
}
int4 unaligned(const m128_u *p, int4 x)
{
    m128 y = *p;
    return sum(x, (int4)y);
}
int4 packed(const struct after_a_byte *p, int4 x)
{
    m128 y = p->v;
    return sum(x, (int4)y);
}
int4 either(int k, const m128 *p, const m128_u *q, int4 x)
{
    m128 y = k ? *p : *q;
    return sum(x, (int4)y);
}
