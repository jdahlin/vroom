/* Integer reductions of one to four terms a round, on lanes and one at a time: the volatile
 * accumulator keeps the second loop scalar (vir/pass/vectorize.cpp: reduction_terms_find, the
 * counter's lanes, an accumulator for each of the body's two copies). */
#define MOST 70

#define REDUCTION(NAME, TYPE, UPDATE)                                          \
    __attribute__((noinline)) static TYPE NAME(                                \
        const TYPE *a, const TYPE *b, TYPE r, int from, int n)                 \
    {                                                                          \
        for (int i = from; i < n; i++)                                         \
            UPDATE;                                                            \
        return r;                                                              \
    }                                                                          \
    __attribute__((noinline)) static TYPE NAME##_scalar(                       \
        const TYPE *a, const TYPE *b, TYPE start, int from, int n)             \
    {                                                                          \
        volatile TYPE r = start;                                               \
        for (int i = from; i < n; i++)                                         \
            UPDATE;                                                            \
        return r;                                                              \
    }

typedef unsigned Word;
typedef unsigned long Long;

#define EACH(F, S, T)                                                          \
    F(sum##S, T, r = r + a[i])                                                 \
    F(sum_two##S, T, r = r + a[i] + b[i])                                      \
    F(less##S, T, r = r - a[i] + b[i] - (T)i)                                  \
    F(behind##S, T, r = b[i] + (a[i] * 3 + r))                                 \
    F(xor##S, T, r = r ^ a[i])                                                 \
    F(xor_count##S, T, r = r ^ (T)(i + 1) ^ a[i])                              \
    F(xor_four##S, T, r = r ^ (T)(i * 5) ^ a[i] ^ (T)(9 - i) ^ b[i])           \
    F(or##S, T, r = r | a[i])                                                  \
    F(or_two##S, T, r = b[i] | (r | (a[i] & 0x10101)))                         \
    F(and##S, T, r = r & a[i])                                                 \
    F(and_two##S, T, r = r & (a[i] | 0xff) & (b[i] | (T)i))                    \
    F(from##S, T, r = a[i] - r)                                                \
    F(mixed##S, T, r = (r ^ a[i]) + b[i])                                      \
    F(twice##S, T, r = r + (r & a[i]))                                         \
    F(counted##S, T, r = r + (a[i] < b[i]))                                    \
    F(flipped##S, T, r = r ^ (a[i] < b[i]))

EACH(REDUCTION, _word, Word)
EACH(REDUCTION, _long, Long)

#define CHECK(NAME, TYPE, UPDATE)                                              \
    if (NAME(a_##TYPE, b_##TYPE, (TYPE)start, from, n) !=                      \
        NAME##_scalar(a_##TYPE, b_##TYPE, (TYPE)start, from, n))               \
        return 1;

int main(void)
{
    static const unsigned long starts[] = {0, ~0ul, 0x8000000080000000ul, 12345};
    static Word a_Word[MOST], b_Word[MOST];
    static Long a_Long[MOST], b_Long[MOST];
    unsigned long x = 88172645463325252ul;

    for (int i = 0; i < MOST; i++) {
        x ^= x << 13, x ^= x >> 7, x ^= x << 17;
        a_Long[i] = x, a_Word[i] = (Word)x;
        x ^= x << 13, x ^= x >> 7, x ^= x << 17;
        b_Long[i] = x, b_Word[i] = (Word)(x >> 9);
        /* (few zeros, so that an and of all keeps something) */
        if (i % 3)
            a_Long[i] |= 0xfffffffffff0ffful, a_Word[i] |= 0xffff0fffu;
    }
    for (int s = 0; s < 4; s++)
        for (int from = 0; from < 4; from++)
            for (int n = 0; n <= MOST; n++) {
                const unsigned long start = starts[s];
                EACH(CHECK, _word, Word)
                EACH(CHECK, _long, Long)
            }
    return 0;
}
