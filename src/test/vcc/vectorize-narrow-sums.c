/* sums of elements of 1 and 2 bytes, with a sign and without, in an int and in a sum as narrow, of elements and
   of what is computed from them: as the loop without lanes has them, for every count */
#include <stdio.h>

#define SUMS(T, name)                                                                                       \
    static T name##_data[300];                                                                              \
    __attribute__((noinline)) static int name##_wide(const T *p, int n, int s)                               \
    { for (int i = 0; i < n; i++) s += p[i]; return s; }                                                    \
    __attribute__((noinline)) static T name##_same(const T *p, int n, T s)                                  \
    { for (int i = 0; i < n; i++) s += p[i]; return s; }                                                    \
    __attribute__((noinline)) static T name##_with(const T *p, int n, T v)                                  \
    { T s = 0; for (int i = 0; i < n; i++) s += (T)(p[i] + v); return s; }                                  \
    __attribute__((noinline)) static T name##_mixed(const T *p, int n, T v)                                 \
    { T s = 7; for (int i = 0; i < n; i++) s -= (T)(p[i] * v - (p[i] ^ 21)); return s; }                    \
    __attribute__((noinline)) static int name##_widened(const T *p, int n, T v)                             \
    { int s = 0; for (int i = 0; i < n; i++) s += (T)(p[i] + v); return s; }                                \
    __attribute__((noinline)) static void name##_stored(T *to, const T *p, int n, T v)                      \
    { for (int i = 0; i < n; i++) to[i] = (T)(p[i] * v + 3); }                                              \
    static int name##_check(void)                                                                           \
    {                                                                                                       \
        static T to[300];                                                                                   \
        int bad = 0;                                                                                        \
        for (int i = 0; i < 300; i++) name##_data[i] = (T)(i % 5 ? i * 40503u >> 3 : 0x8080u - (i % 2));    \
        for (int n = 0; n < 290; n += 1 + n / 40)                                                           \
            for (int from = 0; from < 3; from++) {                                                          \
                const T *p = name##_data + from, v = (T)(n * 771 - 90);                                     \
                int wide = 5, widened = 0;                                                                  \
                T same = v, with = 0, mixed = 7;                                                            \
                for (volatile int i = 0; i < n; i++) {                                                      \
                    wide += p[i], same += p[i], with += (T)(p[i] + v), widened += (T)(p[i] + v);            \
                    mixed -= (T)(p[i] * v - (p[i] ^ 21));                                                   \
                }                                                                                           \
                bad += name##_wide(p, n, 5) != wide;                                                        \
                bad += name##_same(p, n, v) != same;                                                        \
                bad += name##_with(p, n, v) != with;                                                        \
                bad += name##_mixed(p, n, v) != mixed;                                                      \
                bad += name##_widened(p, n, v) != widened;                                                  \
                name##_stored(to, p, n, v);                                                                 \
                for (volatile int i = 0; i < n; i++) bad += to[i] != (T)(p[i] * v + 3);                     \
            }                                                                                               \
        if (bad) printf(#name ": %d wrong\n", bad);                                                         \
        return bad;                                                                                         \
    }
SUMS(signed char, schar)
SUMS(unsigned char, uchar)
SUMS(short, half)
SUMS(unsigned short, uhalf)

int main(void)
{
    return (schar_check() | uchar_check() | half_check() | uhalf_check()) != 0;
}
