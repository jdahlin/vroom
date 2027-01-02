// and, or and xor of bytes side by side, which wide-logic does 4, 8 or 16 at once: with a key of their
// own, one that overlaps them from in front or behind, with constants, and of halves.
extern "C" int printf(const char *, ...);

using u8 = unsigned char;
using u16 = unsigned short;

__attribute__((noinline)) void fill(u8 *to, int n, int by)
{
    for (int i = 0; i < n; i++)
        to[i] = static_cast<u8>(i * by + (i >> 2));
}
__attribute__((noinline)) void mix(u8 *s)
{
    for (int i = 0; i < 16; i++)
        s[i] = static_cast<u8>(s[i] * 5 + s[(i + 1) & 15]);
}
__attribute__((noinline)) void print(const char *what, const void *p, int n)
{
    printf("%s", what);
    for (int i = 0; i < n; i++)
        printf(" %02x", static_cast<const u8 *>(p)[i]);
    printf("\n");
}

/* the state is this frame's, the key cannot be in it */
__attribute__((noinline)) void rounds(const u8 *key, u8 *out)
{
    u8 state[16];
    fill(state, 16, 3);
    for (int round = 0; round < 4; round++) {
        mix(state);
        for (int i = 0; i < 16; i++)
            state[i] ^= key[round * 16 + i];
    }
    mix(state);
    for (int i = 0; i < 16; i++)
        out[i] = state[i] | key[i];
}

/* p and q may overlap: what the first round writes the next may read */
__attribute__((noinline)) void join(u8 *p, const u8 *q)
{
    p[0] ^= q[0], p[1] ^= q[1], p[2] ^= q[2], p[3] ^= q[3];
    p[4] ^= q[4], p[5] ^= q[5], p[6] ^= q[6], p[7] ^= q[7];
}

/* one object: the distance is known */
__attribute__((noinline)) void join_near(u8 *p)
{
    p[0] ^= p[1], p[1] ^= p[2], p[2] ^= p[3], p[3] ^= p[4];
    p[9] ^= p[8], p[10] ^= p[9], p[11] ^= p[10], p[12] ^= p[11];
}

/* all read first */
__attribute__((noinline)) void join_restrict(u8 *__restrict p, const u8 *q)
{
    const u8 a = q[0], b = q[1], c = q[2], d = q[3];
    p[3] = p[3] & d, p[2] = c & p[2], p[1] = p[1] & b, p[0] = a & p[0];
}

__attribute__((noinline)) void constants(u8 *p, u16 *w)
{
    p[0] |= 1, p[1] |= 0x80, p[2] |= 4, p[3] |= 0xf0;
    p[4] ^= 0xff, p[5] ^= 0xff, p[6] ^= 0xff, p[7] ^= 0xff;
    p[8] ^= 1, p[9] ^= 2, p[10] ^= 3, p[11] |= 4;
    w[0] &= 0xff00, w[1] &= 0x0ff0, w[2] &= 0x8001, w[3] &= 0xfffe;
}

/* a byte is read while the others wait, and one is written twice */
__attribute__((noinline)) int read_between(u8 *p)
{
    p[0] ^= 1, p[1] ^= 2, p[2] ^= 3;
    const int seen = p[1];
    p[3] ^= 4;
    p[0] ^= 0x10, p[1] ^= 0x20, p[2] ^= 0x30, p[3] ^= 0x40;
    return seen;
}

int main()
{
    u8 key[64], out[16], text[32];
    u16 words[4] = {0x1234, 0x5678, 0x9abc, 0xdef1};

    fill(key, 64, 7);
    rounds(key, out);
    print("rounds", out, 16);
    for (int distance = -9; distance <= 9; distance += 3) {
        fill(text, 32, 11);
        join(text + 10, text + 10 + distance);
        print("join", text, 32);
    }
    fill(text, 32, 13);
    join_near(text);
    print("near", text, 32);
    join_restrict(text, key);
    print("restrict", text, 32);
    constants(text, words);
    print("constants", text, 32);
    print("words", words, 8);
    const int seen = read_between(text + 3);
    printf("%d", seen);
    print(" between", text, 16);
}
