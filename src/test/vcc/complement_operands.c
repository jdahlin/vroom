/* and, or and xor with a complement, shifted or of another width, and of a value with its own complement */
#define N __attribute__((noinline))
typedef unsigned long long u64;
typedef unsigned u32;

N u64 and64(u64 a, u64 b) { return a & ~b; }
N u64 or64(u64 a, u64 b) { return a | ~b; }
N u64 xor64(u64 a, u64 b) { return a ^ ~b; }
N u32 and32(u32 a, u32 b) { return ~b & a; }
N u32 or32(u32 a, u32 b) { return ~b | a; }
N u32 xor32(u32 a, u32 b) { return ~b ^ a; }
N u64 and_shifted(u64 a, u64 b) { return a & ~(b << 7); }
N u64 or_shifted(u64 a, u64 b) { return a | ~(b >> 9); }
N long long xor_shifted(long long a, long long b) { return a ^ ~(b >> 5); }
N u32 and_rotated(u32 a, u32 b) { return a & ~(b << 7 | b >> 25); }
N u64 word_in_long_or(u64 a, u32 b) { return a | ~b; }
N u64 word_in_long_xor(u64 a, u32 b) { return a ^ ~b; }
N u64 word_in_long_and(u64 a, u32 b) { return a & ~b; }
N u32 long_in_word(u32 a, u64 b) { return a & (u32)~b; }
N u32 long_in_word_shifted(u32 a, u64 b) { return a | (u32)~(b >> 20); }
N int none_left(u64 a, u64 b) { return (a & ~b) == 0; }
N int word_none_left(u32 a, u32 b) { return (a & ~b) != 0; }
N int negative_left(long long a, long long b) { return (a & ~b) < 0; }
N u64 read_twice(u64 a, u64 b) { u64 c = ~b; return (a & c) + c; }
static inline u64 both(u64 a, u64 b) { return a & b; }
static inline u64 either(u64 a, u64 b) { return a | b; }
static inline u64 one(u64 a, u64 b) { return a ^ b; }
static inline u64 complement(u64 a) { return ~a; }
N u64 own_and(u64 a) { return both(a, complement(a)); }
N u64 own_or(u64 a) { return either(complement(a), a); }
N u64 own_xor(u64 a) { return one(a, complement(a)); }
N u32 own_or32(u32 a) { u32 c = ~a; return c | a; }

int main(void)
{
    u64 a = 0xf0f0123456789abcull, b = 0x8ff0ff00aa55c33cull;
    u32 c = 0x9abcdef0u, d = 0xc3a5f00fu;

    if (and64(a, b) != 0x7000003454281880ull)
        return 1;
    if (or64(a, b) != (a | (b ^ ~0ull)) || xor64(a, b) != (a ^ b ^ ~0ull))
        return 2;
    if (and32(c, d) != 0x18180ef0u || or32(c, d) != 0xbefedff0u || xor32(c, d) != 0xa6e6d100u)
        return 3;
    if (and_shifted(a, b) != (a & ((b << 7) ^ ~0ull)))
        return 4;
    if (or_shifted(a, b) != (a | ((b >> 9) ^ ~0ull)))
        return 5;
    if (xor_shifted((long long)a, (long long)b) != (long long)(a ^ ((u64)((long long)b >> 5) ^ ~0ull)))
        return 6;
    if (and_rotated(c, d) != (c & ((d << 7 | d >> 25) ^ 0xffffffffu)))
        return 7;
    if (word_in_long_or(a, d) >> 32 != a >> 32 || word_in_long_xor(a, d) >> 32 != a >> 32 ||
        word_in_long_and(a, d) >> 32)
        return 8;
    if (long_in_word(c, b) != (c & 0x55aa3cc3u))
        return 9;
    if (long_in_word_shifted(c, b) != (c | ((u32)(b >> 20) ^ 0xffffffffu)))
        return 10;
    if (none_left(a, b) || !none_left(a & b, b) || !word_none_left(c, d) || word_none_left(c & d, d))
        return 11;
    if (negative_left(-1, -1) || !negative_left(-1, 1) || negative_left(1, 1))
        return 12;
    if (read_twice(a, b) != (a & (b ^ ~0ull)) + (b ^ ~0ull))
        return 13;
    if (own_and(a) || own_or(a) != ~0ull || own_xor(a) != ~0ull || own_or32(c) != 0xffffffffu)
        return 14;
    return 0;
}
