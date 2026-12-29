/* Numbers put together from bytes: at every alignment, in both orders, of 2, 4 and 8 bytes, and with
   a store between the loads that writes one of the bytes (vir/pass/byte-loads.cpp). */
extern int printf(const char *, ...);
typedef unsigned char u8;
typedef unsigned long long u64;

__attribute__((noinline)) unsigned l2(const u8 *p) { return p[0] | p[1] << 8; }
__attribute__((noinline)) unsigned b2(const u8 *p) { return p[1] | p[0] << 8; }
__attribute__((noinline)) unsigned l4(const u8 *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24;
}
__attribute__((noinline)) unsigned b4(const u8 *p)
{
    return p[3] + (p[2] << 8) + (p[1] << 16) + ((unsigned)p[0] << 24);
}
__attribute__((noinline)) u64 b4wide(const u8 *p)
{
    return p[3] | (u64)p[2] << 8 | (u64)p[1] << 16 | (u64)p[0] << 24;
}
/* the sign of the highest byte goes to the upper half */
__attribute__((noinline)) long long s4(const signed char *p)
{
    return (u8)p[0] | (u8)p[1] << 8 | (u8)p[2] << 16 | p[3] * 16777216;
}
__attribute__((noinline)) u64 l8(const u8 *p) { return l4(p) | (u64)l4(p + 4) << 32; }
static inline unsigned half(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }
__attribute__((noinline)) u64 h8(const u8 *p) { return half(p) | (u64)half(p + 4) << 32; }
__attribute__((noinline)) u64 b8(const u8 *p)
{
    u64 v = 0;
    for (int i = 0; i < 8; i++)
        v = v << 8 | p[i];
    return v;
}
/* halves in the wrong order are no number of eight bytes */
__attribute__((noinline)) u64 x8(const u8 *p) { return half(p + 4) | (u64)half(p) << 32; }
__attribute__((noinline)) unsigned written(const u8 *p, u8 *q)
{
    unsigned low = p[0] | p[1] << 8;
    *q = 0xee;
    return low | p[2] << 16 | (unsigned)p[3] << 24;
}
__attribute__((noinline)) unsigned overlap(const u8 *p) { return p[0] + (p[1] << 8) + (p[2] << 8); }

int main(void)
{
    u8 a[24];
    for (int i = 0; i < 24; i++)
        a[i] = (u8)(0x91 + 37 * i);
    for (int i = 0; i < 8; i++) {
        const u8 *p = a + i;
        printf("%x %x %x %x %llx %llx %llx %llx %llx %llx %x\n", l2(p), b2(p), l4(p), b4(p),
               b4wide(p), s4((const signed char *)p), l8(p), h8(p), b8(p), x8(p), overlap(p));
    }
    for (int i = 0; i < 4; i++) {
        u8 b[4] = {1, 2, 3, 4};
        printf("%x\n", written(b, b + i));
    }
    return 0;
}
