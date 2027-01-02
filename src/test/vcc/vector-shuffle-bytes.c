/* Shuffles of the bytes of two vectors, and of one with itself, zeros among them: against the same
   bytes moved one by one.  The masks are every form that arm64 has an instruction for (zip, uzp, trn,
   ext, dup, rev, ushll) at each lane size, with the vectors either way round, and others that
   take ins or tbl (arch/a64/vir/vector-moves.cpp).  The result is also made where an operand was. */
#include <stdio.h>
#include <string.h>

typedef unsigned char Bytes __attribute__((vector_size(16)));

static unsigned char first[16], second[16];
static int failed, count;

static __attribute__((noinline)) void check(const Bytes *got, const unsigned char *from,
                                            const unsigned char *a, const unsigned char *b, int line)
{
    unsigned char bytes[16];

    memcpy(bytes, got, 16);
    count++;
    for (int i = 0; i < 16; i++) {
        unsigned char wanted = from[i] >= 32 ? 0 : from[i] >= 16 ? b[from[i] - 16] : a[from[i]];
        if (bytes[i] != wanted) {
            failed++;
            printf("line %d: byte %d is %d, not %d\n", line, i, bytes[i], wanted);
            return;
        }
    }
}

/* byte n of a, then b, then zeros */
#define BYTE(n) ((n) >= 32 ? 0 : (n) >= 16 ? b[(n) & 15] : a[(n) & 15])
#define SHUFFLED(...) SHUFFLED_(__VA_ARGS__)
#define SHUFFLED_(c0, c1, c2, c3, c4, c5, c6, c7, c8, c9, c10, c11, c12, c13, c14, c15)            \
    (Bytes){BYTE(c0), BYTE(c1), BYTE(c2),  BYTE(c3),  BYTE(c4),  BYTE(c5),  BYTE(c6),  BYTE(c7),   \
            BYTE(c8), BYTE(c9), BYTE(c10), BYTE(c11), BYTE(c12), BYTE(c13), BYTE(c14), BYTE(c15)}

#define CASE(name, ...)                                                                            \
    static __attribute__((noinline)) Bytes two_##name(Bytes a, Bytes b)                            \
    {                                                                                              \
        return SHUFFLED(__VA_ARGS__);                                                              \
    }                                                                                              \
    static __attribute__((noinline)) Bytes swapped_##name(Bytes b, Bytes a)                        \
    {                                                                                              \
        return SHUFFLED(__VA_ARGS__);                                                              \
    }                                                                                              \
    static __attribute__((noinline)) Bytes one_##name(Bytes a)                                     \
    {                                                                                              \
        Bytes b = a;                                                                               \
        return SHUFFLED(__VA_ARGS__);                                                              \
    }                                                                                              \
    static __attribute__((noinline)) Bytes kept_##name(Bytes c, Bytes a, Bytes b)                  \
    {                                                                                              \
        c ^= SHUFFLED(__VA_ARGS__);                                                                \
        return c ^ a ^ b;                                                                          \
    }                                                                                              \
    static void run_##name(void)                                                                   \
    {                                                                                              \
        static const unsigned char from[16] = {__VA_ARGS__};                                       \
        Bytes a, b, r;                                                                             \
        memcpy(&a, first, 16);                                                                     \
        memcpy(&b, second, 16);                                                                    \
        r = two_##name(a, b);                                                                      \
        check(&r, from, first, second, __LINE__);                                                  \
        r = swapped_##name(b, a);                                                                  \
        check(&r, from, first, second, __LINE__);                                                  \
        r = one_##name(a);                                                                         \
        check(&r, from, first, first, __LINE__);                                                   \
        r = kept_##name(a, a, b) ^ b;                                                              \
        check(&r, from, first, second, __LINE__);                                                  \
    }

/* clang-format off */
CASE(0, 0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5, 21, 6, 22, 7, 23)
CASE(1, 8, 24, 9, 25, 10, 26, 11, 27, 12, 28, 13, 29, 14, 30, 15, 31)
CASE(2, 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30)
CASE(3, 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31)
CASE(4, 0, 16, 2, 18, 4, 20, 6, 22, 8, 24, 10, 26, 12, 28, 14, 30)
CASE(5, 1, 17, 3, 19, 5, 21, 7, 23, 9, 25, 11, 27, 13, 29, 15, 31)
CASE(6, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16)
CASE(7, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30)
CASE(8, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15)
CASE(9, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17)
CASE(10, 1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14)
CASE(11, 3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12)
CASE(12, 7, 6, 5, 4, 3, 2, 1, 0, 15, 14, 13, 12, 11, 10, 9, 8)
CASE(13, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15)
CASE(14, 0, 32, 1, 32, 2, 32, 3, 32, 4, 32, 5, 32, 6, 32, 7, 32)
CASE(15, 8, 32, 9, 32, 10, 32, 11, 32, 12, 32, 13, 32, 14, 32, 15, 32)
CASE(16, 16, 0, 17, 1, 18, 2, 19, 3, 20, 4, 21, 5, 22, 6, 23, 7)
CASE(17, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7)
CASE(18, 24, 8, 25, 9, 26, 10, 27, 11, 28, 12, 29, 13, 30, 14, 31, 15)
CASE(19, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 14, 15, 15)
CASE(20, 16, 18, 20, 22, 24, 26, 28, 30, 0, 2, 4, 6, 8, 10, 12, 14)
CASE(21, 0, 2, 4, 6, 8, 10, 12, 14, 0, 2, 4, 6, 8, 10, 12, 14)
CASE(22, 17, 19, 21, 23, 25, 27, 29, 31, 1, 3, 5, 7, 9, 11, 13, 15)
CASE(23, 1, 3, 5, 7, 9, 11, 13, 15, 1, 3, 5, 7, 9, 11, 13, 15)
CASE(24, 16, 0, 18, 2, 20, 4, 22, 6, 24, 8, 26, 10, 28, 12, 30, 14)
CASE(25, 0, 0, 2, 2, 4, 4, 6, 6, 8, 8, 10, 10, 12, 12, 14, 14)
CASE(26, 17, 1, 19, 3, 21, 5, 23, 7, 25, 9, 27, 11, 29, 13, 31, 15)
CASE(27, 1, 1, 3, 3, 5, 5, 7, 7, 9, 9, 11, 11, 13, 13, 15, 15)
CASE(28, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 0)
CASE(29, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0)
CASE(30, 31, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14)
CASE(31, 15, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14)
CASE(32, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31)
CASE(33, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1)
CASE(34, 17, 16, 19, 18, 21, 20, 23, 22, 25, 24, 27, 26, 29, 28, 31, 30)
CASE(35, 19, 18, 17, 16, 23, 22, 21, 20, 27, 26, 25, 24, 31, 30, 29, 28)
CASE(36, 23, 22, 21, 20, 19, 18, 17, 16, 31, 30, 29, 28, 27, 26, 25, 24)
CASE(37, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31)
CASE(38, 16, 32, 17, 32, 18, 32, 19, 32, 20, 32, 21, 32, 22, 32, 23, 32)
CASE(39, 24, 32, 25, 32, 26, 32, 27, 32, 28, 32, 29, 32, 30, 32, 31, 32)
CASE(40, 20, 9, 25, 3, 4, 6, 23, 3, 13, 2, 5, 27, 26, 4, 15, 5)
CASE(41, 27, 3, 7, 14, 3, 25, 3, 14, 2, 8, 18, 26, 9, 7, 19, 11)
CASE(42, 6, 12, 23, 6, 4, 3, 13, 31, 27, 20, 29, 29, 23, 19, 15, 11)
CASE(43, 15, 5, 19, 31, 21, 28, 18, 4, 7, 26, 10, 21, 9, 31, 26, 2)
CASE(44, 4, 20, 21, 22, 31, 29, 4, 5, 17, 30, 4, 3, 19, 28, 18, 24)
CASE(45, 22, 1, 29, 22, 10, 7, 31, 3, 13, 18, 8, 15, 25, 25, 31, 5)
CASE(46, 10, 28, 25, 17, 8, 27, 17, 26, 22, 24, 14, 9, 5, 11, 9, 14)
CASE(47, 14, 0, 31, 11, 16, 18, 0, 9, 26, 23, 20, 8, 3, 29, 25, 25)
CASE(48, 32, 32, 25, 12, 32, 10, 21, 6, 9, 23, 4, 24, 32, 32, 7, 32)
CASE(49, 32, 19, 9, 32, 30, 1, 23, 32, 32, 23, 22, 21, 12, 25, 32, 22)
CASE(50, 32, 32, 32, 32, 23, 14, 32, 32, 32, 32, 22, 32, 32, 32, 21, 32)
CASE(51, 25, 10, 8, 32, 32, 22, 8, 0, 32, 12, 32, 32, 32, 32, 8, 32)
CASE(52, 0, 26, 8, 3, 4, 5, 6, 7, 8, 11, 10, 11, 12, 13, 14, 15)
CASE(53, 0, 3, 2, 3, 28, 5, 4, 7, 8, 9, 10, 11, 12, 13, 14, 16)
CASE(54, 12, 8, 2, 3, 4, 5, 6, 7, 8, 9, 23, 11, 29, 13, 25, 10)
CASE(55, 14, 1, 2, 3, 4, 5, 6, 1, 8, 9, 24, 11, 12, 13, 14, 14)
CASE(56, 0, 1, 16, 17, 2, 3, 18, 19, 4, 5, 20, 21, 6, 7, 22, 23)
CASE(57, 8, 9, 24, 25, 10, 11, 26, 27, 12, 13, 28, 29, 14, 15, 30, 31)
CASE(58, 0, 1, 4, 5, 8, 9, 12, 13, 16, 17, 20, 21, 24, 25, 28, 29)
CASE(59, 2, 3, 6, 7, 10, 11, 14, 15, 18, 19, 22, 23, 26, 27, 30, 31)
CASE(60, 0, 1, 16, 17, 4, 5, 20, 21, 8, 9, 24, 25, 12, 13, 28, 29)
CASE(61, 2, 3, 18, 19, 6, 7, 22, 23, 10, 11, 26, 27, 14, 15, 30, 31)
CASE(62, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17)
CASE(63, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29)
CASE(64, 14, 15, 14, 15, 14, 15, 14, 15, 14, 15, 14, 15, 14, 15, 14, 15)
CASE(65, 18, 19, 18, 19, 18, 19, 18, 19, 18, 19, 18, 19, 18, 19, 18, 19)
CASE(66, 2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13)
CASE(67, 6, 7, 4, 5, 2, 3, 0, 1, 14, 15, 12, 13, 10, 11, 8, 9)
CASE(68, 0, 1, 32, 32, 2, 3, 32, 32, 4, 5, 32, 32, 6, 7, 32, 32)
CASE(69, 8, 9, 32, 32, 10, 11, 32, 32, 12, 13, 32, 32, 14, 15, 32, 32)
CASE(70, 16, 17, 0, 1, 18, 19, 2, 3, 20, 21, 4, 5, 22, 23, 6, 7)
CASE(71, 0, 1, 0, 1, 2, 3, 2, 3, 4, 5, 4, 5, 6, 7, 6, 7)
CASE(72, 24, 25, 8, 9, 26, 27, 10, 11, 28, 29, 12, 13, 30, 31, 14, 15)
CASE(73, 8, 9, 8, 9, 10, 11, 10, 11, 12, 13, 12, 13, 14, 15, 14, 15)
CASE(74, 16, 17, 20, 21, 24, 25, 28, 29, 0, 1, 4, 5, 8, 9, 12, 13)
CASE(75, 0, 1, 4, 5, 8, 9, 12, 13, 0, 1, 4, 5, 8, 9, 12, 13)
CASE(76, 18, 19, 22, 23, 26, 27, 30, 31, 2, 3, 6, 7, 10, 11, 14, 15)
CASE(77, 2, 3, 6, 7, 10, 11, 14, 15, 2, 3, 6, 7, 10, 11, 14, 15)
CASE(78, 16, 17, 0, 1, 20, 21, 4, 5, 24, 25, 8, 9, 28, 29, 12, 13)
CASE(79, 0, 1, 0, 1, 4, 5, 4, 5, 8, 9, 8, 9, 12, 13, 12, 13)
CASE(80, 18, 19, 2, 3, 22, 23, 6, 7, 26, 27, 10, 11, 30, 31, 14, 15)
CASE(81, 2, 3, 2, 3, 6, 7, 6, 7, 10, 11, 10, 11, 14, 15, 14, 15)
CASE(82, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 0, 1)
CASE(83, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0, 1)
CASE(84, 30, 31, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13)
CASE(85, 14, 15, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13)
CASE(86, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31)
CASE(87, 2, 3, 2, 3, 2, 3, 2, 3, 2, 3, 2, 3, 2, 3, 2, 3)
CASE(88, 18, 19, 16, 17, 22, 23, 20, 21, 26, 27, 24, 25, 30, 31, 28, 29)
CASE(89, 22, 23, 20, 21, 18, 19, 16, 17, 30, 31, 28, 29, 26, 27, 24, 25)
CASE(90, 16, 17, 32, 32, 18, 19, 32, 32, 20, 21, 32, 32, 22, 23, 32, 32)
CASE(91, 24, 25, 32, 32, 26, 27, 32, 32, 28, 29, 32, 32, 30, 31, 32, 32)
CASE(92, 6, 7, 4, 5, 16, 17, 16, 17, 2, 3, 10, 11, 16, 17, 8, 9)
CASE(93, 26, 27, 16, 17, 24, 25, 8, 9, 30, 31, 20, 21, 4, 5, 16, 17)
CASE(94, 2, 3, 10, 11, 26, 27, 4, 5, 16, 17, 0, 1, 4, 5, 16, 17)
CASE(95, 4, 5, 14, 15, 4, 5, 16, 17, 6, 7, 28, 29, 0, 1, 20, 21)
CASE(96, 26, 27, 16, 17, 8, 9, 2, 3, 14, 15, 6, 7, 10, 11, 16, 17)
CASE(97, 2, 3, 10, 11, 12, 13, 18, 19, 18, 19, 12, 13, 18, 19, 28, 29)
CASE(98, 10, 11, 16, 17, 22, 23, 0, 1, 16, 17, 2, 3, 0, 1, 0, 1)
CASE(99, 12, 13, 30, 31, 14, 15, 28, 29, 6, 7, 26, 27, 30, 31, 24, 25)
CASE(100, 18, 19, 32, 32, 12, 13, 32, 32, 2, 3, 0, 1, 32, 32, 10, 11)
CASE(101, 32, 32, 18, 19, 18, 19, 28, 29, 32, 32, 28, 29, 32, 32, 32, 32)
CASE(102, 14, 15, 18, 19, 22, 23, 32, 32, 24, 25, 32, 32, 12, 13, 0, 1)
CASE(103, 16, 17, 32, 32, 32, 32, 32, 32, 18, 19, 4, 5, 32, 32, 30, 31)
CASE(104, 0, 1, 2, 3, 4, 5, 26, 27, 8, 9, 0, 1, 14, 15, 14, 15)
CASE(105, 0, 1, 2, 3, 24, 25, 2, 3, 8, 9, 10, 11, 12, 13, 14, 15)
CASE(106, 0, 1, 4, 5, 4, 5, 6, 7, 16, 17, 16, 17, 12, 13, 14, 15)
CASE(107, 28, 29, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 12, 13, 14, 15)
CASE(108, 0, 1, 2, 3, 16, 17, 18, 19, 4, 5, 6, 7, 20, 21, 22, 23)
CASE(109, 8, 9, 10, 11, 24, 25, 26, 27, 12, 13, 14, 15, 28, 29, 30, 31)
CASE(110, 0, 1, 2, 3, 8, 9, 10, 11, 16, 17, 18, 19, 24, 25, 26, 27)
CASE(111, 4, 5, 6, 7, 12, 13, 14, 15, 20, 21, 22, 23, 28, 29, 30, 31)
CASE(112, 0, 1, 2, 3, 16, 17, 18, 19, 8, 9, 10, 11, 24, 25, 26, 27)
CASE(113, 4, 5, 6, 7, 20, 21, 22, 23, 12, 13, 14, 15, 28, 29, 30, 31)
CASE(114, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19)
CASE(115, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27)
CASE(116, 12, 13, 14, 15, 12, 13, 14, 15, 12, 13, 14, 15, 12, 13, 14, 15)
CASE(117, 20, 21, 22, 23, 20, 21, 22, 23, 20, 21, 22, 23, 20, 21, 22, 23)
CASE(118, 4, 5, 6, 7, 0, 1, 2, 3, 12, 13, 14, 15, 8, 9, 10, 11)
CASE(119, 0, 1, 2, 3, 32, 32, 32, 32, 4, 5, 6, 7, 32, 32, 32, 32)
CASE(120, 8, 9, 10, 11, 32, 32, 32, 32, 12, 13, 14, 15, 32, 32, 32, 32)
CASE(121, 16, 17, 18, 19, 0, 1, 2, 3, 20, 21, 22, 23, 4, 5, 6, 7)
CASE(122, 0, 1, 2, 3, 0, 1, 2, 3, 4, 5, 6, 7, 4, 5, 6, 7)
CASE(123, 24, 25, 26, 27, 8, 9, 10, 11, 28, 29, 30, 31, 12, 13, 14, 15)
CASE(124, 8, 9, 10, 11, 8, 9, 10, 11, 12, 13, 14, 15, 12, 13, 14, 15)
CASE(125, 16, 17, 18, 19, 24, 25, 26, 27, 0, 1, 2, 3, 8, 9, 10, 11)
CASE(126, 0, 1, 2, 3, 8, 9, 10, 11, 0, 1, 2, 3, 8, 9, 10, 11)
CASE(127, 20, 21, 22, 23, 28, 29, 30, 31, 4, 5, 6, 7, 12, 13, 14, 15)
CASE(128, 4, 5, 6, 7, 12, 13, 14, 15, 4, 5, 6, 7, 12, 13, 14, 15)
CASE(129, 16, 17, 18, 19, 0, 1, 2, 3, 24, 25, 26, 27, 8, 9, 10, 11)
CASE(130, 0, 1, 2, 3, 0, 1, 2, 3, 8, 9, 10, 11, 8, 9, 10, 11)
CASE(131, 20, 21, 22, 23, 4, 5, 6, 7, 28, 29, 30, 31, 12, 13, 14, 15)
CASE(132, 4, 5, 6, 7, 4, 5, 6, 7, 12, 13, 14, 15, 12, 13, 14, 15)
CASE(133, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 0, 1, 2, 3)
CASE(134, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0, 1, 2, 3)
CASE(135, 28, 29, 30, 31, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11)
CASE(136, 12, 13, 14, 15, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11)
CASE(137, 28, 29, 30, 31, 28, 29, 30, 31, 28, 29, 30, 31, 28, 29, 30, 31)
CASE(138, 4, 5, 6, 7, 4, 5, 6, 7, 4, 5, 6, 7, 4, 5, 6, 7)
CASE(139, 20, 21, 22, 23, 16, 17, 18, 19, 28, 29, 30, 31, 24, 25, 26, 27)
CASE(140, 16, 17, 18, 19, 32, 32, 32, 32, 20, 21, 22, 23, 32, 32, 32, 32)
CASE(141, 24, 25, 26, 27, 32, 32, 32, 32, 28, 29, 30, 31, 32, 32, 32, 32)
CASE(142, 16, 17, 18, 19, 16, 17, 18, 19, 8, 9, 10, 11, 0, 1, 2, 3)
CASE(143, 28, 29, 30, 31, 0, 1, 2, 3, 28, 29, 30, 31, 16, 17, 18, 19)
CASE(144, 4, 5, 6, 7, 12, 13, 14, 15, 28, 29, 30, 31, 16, 17, 18, 19)
CASE(145, 16, 17, 18, 19, 28, 29, 30, 31, 28, 29, 30, 31, 28, 29, 30, 31)
CASE(146, 4, 5, 6, 7, 12, 13, 14, 15, 16, 17, 18, 19, 4, 5, 6, 7)
CASE(147, 28, 29, 30, 31, 0, 1, 2, 3, 16, 17, 18, 19, 28, 29, 30, 31)
CASE(148, 4, 5, 6, 7, 28, 29, 30, 31, 16, 17, 18, 19, 24, 25, 26, 27)
CASE(149, 12, 13, 14, 15, 12, 13, 14, 15, 4, 5, 6, 7, 4, 5, 6, 7)
CASE(150, 32, 32, 32, 32, 20, 21, 22, 23, 16, 17, 18, 19, 20, 21, 22, 23)
CASE(151, 32, 32, 32, 32, 24, 25, 26, 27, 8, 9, 10, 11, 32, 32, 32, 32)
CASE(152, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 20, 21, 22, 23)
CASE(153, 20, 21, 22, 23, 32, 32, 32, 32, 24, 25, 26, 27, 12, 13, 14, 15)
CASE(154, 16, 17, 18, 19, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15)
CASE(155, 4, 5, 6, 7, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15)
CASE(156, 0, 1, 2, 3, 4, 5, 6, 7, 16, 17, 18, 19, 12, 13, 14, 15)
CASE(157, 0, 1, 2, 3, 24, 25, 26, 27, 8, 9, 10, 11, 12, 13, 14, 15)
CASE(158, 0, 1, 2, 3, 4, 5, 6, 7, 16, 17, 18, 19, 20, 21, 22, 23)
CASE(159, 8, 9, 10, 11, 12, 13, 14, 15, 24, 25, 26, 27, 28, 29, 30, 31)
CASE(160, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23)
CASE(161, 8, 9, 10, 11, 12, 13, 14, 15, 8, 9, 10, 11, 12, 13, 14, 15)
CASE(162, 24, 25, 26, 27, 28, 29, 30, 31, 24, 25, 26, 27, 28, 29, 30, 31)
CASE(163, 0, 1, 2, 3, 4, 5, 6, 7, 32, 32, 32, 32, 32, 32, 32, 32)
CASE(164, 8, 9, 10, 11, 12, 13, 14, 15, 32, 32, 32, 32, 32, 32, 32, 32)
CASE(165, 16, 17, 18, 19, 20, 21, 22, 23, 0, 1, 2, 3, 4, 5, 6, 7)
CASE(166, 0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7)
CASE(167, 24, 25, 26, 27, 28, 29, 30, 31, 8, 9, 10, 11, 12, 13, 14, 15)
CASE(168, 24, 25, 26, 27, 28, 29, 30, 31, 0, 1, 2, 3, 4, 5, 6, 7)
CASE(169, 8, 9, 10, 11, 12, 13, 14, 15, 0, 1, 2, 3, 4, 5, 6, 7)
CASE(170, 16, 17, 18, 19, 20, 21, 22, 23, 32, 32, 32, 32, 32, 32, 32, 32)
CASE(171, 24, 25, 26, 27, 28, 29, 30, 31, 32, 32, 32, 32, 32, 32, 32, 32)
CASE(172, 0, 1, 2, 3, 4, 5, 6, 7, 24, 25, 26, 27, 28, 29, 30, 31)
CASE(173, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32)
CASE(174, 32, 32, 32, 32, 32, 32, 32, 32, 24, 25, 26, 27, 28, 29, 30, 31)
/* clang-format on */

/* constants: each immediate form of movi, mvni and fmov, and those that are none */
typedef unsigned long long Words __attribute__((vector_size(16)));
#define CONSTANT(name, low, high)                                                                  \
    static __attribute__((noinline)) Words constant_##name(Words v)                                \
    {                                                                                              \
        return v ^ (Words){low, high};                                                             \
    }                                                                                              \
    static void run_constant_##name(void)                                                          \
    {                                                                                              \
        volatile unsigned long long l = low, h = high;                                             \
        Words r = constant_##name((Words){1, 2});                                                  \
        count++;                                                                                   \
        if (r[0] != (l ^ 1) || r[1] != (h ^ 2)) {                                                  \
            failed++;                                                                              \
            printf("line %d: a constant\n", __LINE__);                                             \
        }                                                                                          \
    }

CONSTANT(0, 0xff00ff0000ffffffull, 0xff00ff0000ffffffull)
CONSTANT(1, 0x5a5a5a5a5a5a5a5aull, 0x5a5a5a5a5a5a5a5aull)
CONSTANT(2, 0x0000001200000012ull, 0x0000001200000012ull)
CONSTANT(3, 0x0000120000001200ull, 0x0000120000001200ull)
CONSTANT(4, 0x0012000000120000ull, 0x0012000000120000ull)
CONSTANT(5, 0x1200000012000000ull, 0x1200000012000000ull)
CONSTANT(6, 0xffffff12ffffff12ull, 0xffffff12ffffff12ull)
CONSTANT(7, 0xffff12ffffff12ffull, 0xffff12ffffff12ffull)
CONSTANT(8, 0xff12ffffff12ffffull, 0xff12ffffff12ffffull)
CONSTANT(9, 0x12ffffff12ffffffull, 0x12ffffff12ffffffull)
CONSTANT(10, 0x3f8000003f800000ull, 0x3f8000003f800000ull)
CONSTANT(11, 0xbf800000bf800000ull, 0xbf800000bf800000ull)
CONSTANT(12, 0x4000000040000000ull, 0x4000000040000000ull)
CONSTANT(13, 0x41f8000041f80000ull, 0x41f8000041f80000ull)
CONSTANT(14, 0x3e0000003e000000ull, 0x3e0000003e000000ull)
CONSTANT(15, 0x3d8000003d800000ull, 0x3d8000003d800000ull)
CONSTANT(16, 0x40490fdb40490fdbull, 0x40490fdb40490fdbull)
CONSTANT(17, 0x0012001200120012ull, 0x0012001200120012ull)
CONSTANT(18, 0x123456789abcdef0ull, 0x123456789abcdef0ull)
CONSTANT(19, 0x123456789abcdef0ull, 0ull)
CONSTANT(20, 0ull, 0x123456789abcdef0ull)
CONSTANT(21, 0xffull, 0xff00ull)
CONSTANT(22, 0x3ff0000000000000ull, 0ull)
CONSTANT(23, 0ull, 0ull)
CONSTANT(24, 0x4000000000000000ull, 0x4000000000000000ull)
CONSTANT(25, 0xbfe0000000000000ull, 0xbfe0000000000000ull)
CONSTANT(26, 0x403f000000000000ull, 0x403f000000000000ull)
CONSTANT(27, 0x3fc0000000000000ull, 0x3fc0000000000000ull)
CONSTANT(28, 0x4040000000000000ull, 0x4040000000000000ull)
CONSTANT(29, 0x3fb0000000000000ull, 0x3fb0000000000000ull)
CONSTANT(30, 0x3fd999999999999aull, 0x3fd999999999999aull)

/* the same in every lane, as a loop's vectors want them */
#define SPLAT(name, type, constant)                                                                \
    static __attribute__((noinline)) void splat_##name(type *restrict p, int n)                    \
    {                                                                                              \
        for (int i = 0; i < n; i++)                                                                \
            p[i] += (type)(constant);                                                              \
    }                                                                                              \
    static void run_splat_##name(void)                                                             \
    {                                                                                              \
        type v[37];                                                                                \
        volatile type k = (type)(constant);                                                        \
        for (int i = 0; i < 37; i++)                                                               \
            v[i] = (type)i;                                                                        \
        splat_##name(v, 37);                                                                       \
        count++;                                                                                   \
        for (int i = 0; i < 37; i++)                                                               \
            if (v[i] != (type)((type)i + k)) {                                                     \
                failed++;                                                                          \
                printf("line %d: lane %d\n", __LINE__, i);                                         \
                break;                                                                             \
            }                                                                                      \
    }

SPLAT(0, unsigned, 0x12)
SPLAT(1, unsigned, 0x1200)
SPLAT(2, unsigned, 0x120000)
SPLAT(3, unsigned, 0x12000000)
SPLAT(4, unsigned, 0xffffff12u)
SPLAT(5, unsigned, 0xffff12ffu)
SPLAT(6, unsigned, 0xff12ffffu)
SPLAT(7, unsigned, 0x12ffffffu)
SPLAT(8, unsigned, 0xff00ffffu)
SPLAT(9, unsigned, 0x12121212)
SPLAT(10, unsigned, 0x12345678)
SPLAT(11, unsigned short, 0x12)
SPLAT(12, unsigned short, 0x1200)
SPLAT(13, unsigned short, 0x1234)
SPLAT(14, unsigned short, 0xff00)
SPLAT(15, float, 2.0f)
SPLAT(16, float, -1.0f)
SPLAT(17, float, 31.0f)
SPLAT(18, float, 0.125f)
SPLAT(19, float, 0.3f)
SPLAT(20, float, 32.0f)
SPLAT(21, float, -0.0f)
SPLAT(22, double, 2.0)
SPLAT(23, double, -1.0)
SPLAT(24, double, 31.0)
SPLAT(25, double, 0.125)
SPLAT(26, double, 0.3)
SPLAT(27, double, 32.0)
SPLAT(28, unsigned long long, 0x12)
SPLAT(29, unsigned long long, 0xff00ff00ff00ff00u)
SPLAT(30, unsigned long long, 0x1234567800000000u)

int main(void)
{
    for (int i = 0; i < 16; i++) {
        first[i] = (unsigned char)(i * 7 + 1);
        second[i] = (unsigned char)(i * 5 + 129);
    }
    run_0();
    run_1();
    run_2();
    run_3();
    run_4();
    run_5();
    run_6();
    run_7();
    run_8();
    run_9();
    run_10();
    run_11();
    run_12();
    run_13();
    run_14();
    run_15();
    run_16();
    run_17();
    run_18();
    run_19();
    run_20();
    run_21();
    run_22();
    run_23();
    run_24();
    run_25();
    run_26();
    run_27();
    run_28();
    run_29();
    run_30();
    run_31();
    run_32();
    run_33();
    run_34();
    run_35();
    run_36();
    run_37();
    run_38();
    run_39();
    run_40();
    run_41();
    run_42();
    run_43();
    run_44();
    run_45();
    run_46();
    run_47();
    run_48();
    run_49();
    run_50();
    run_51();
    run_52();
    run_53();
    run_54();
    run_55();
    run_56();
    run_57();
    run_58();
    run_59();
    run_60();
    run_61();
    run_62();
    run_63();
    run_64();
    run_65();
    run_66();
    run_67();
    run_68();
    run_69();
    run_70();
    run_71();
    run_72();
    run_73();
    run_74();
    run_75();
    run_76();
    run_77();
    run_78();
    run_79();
    run_80();
    run_81();
    run_82();
    run_83();
    run_84();
    run_85();
    run_86();
    run_87();
    run_88();
    run_89();
    run_90();
    run_91();
    run_92();
    run_93();
    run_94();
    run_95();
    run_96();
    run_97();
    run_98();
    run_99();
    run_100();
    run_101();
    run_102();
    run_103();
    run_104();
    run_105();
    run_106();
    run_107();
    run_108();
    run_109();
    run_110();
    run_111();
    run_112();
    run_113();
    run_114();
    run_115();
    run_116();
    run_117();
    run_118();
    run_119();
    run_120();
    run_121();
    run_122();
    run_123();
    run_124();
    run_125();
    run_126();
    run_127();
    run_128();
    run_129();
    run_130();
    run_131();
    run_132();
    run_133();
    run_134();
    run_135();
    run_136();
    run_137();
    run_138();
    run_139();
    run_140();
    run_141();
    run_142();
    run_143();
    run_144();
    run_145();
    run_146();
    run_147();
    run_148();
    run_149();
    run_150();
    run_151();
    run_152();
    run_153();
    run_154();
    run_155();
    run_156();
    run_157();
    run_158();
    run_159();
    run_160();
    run_161();
    run_162();
    run_163();
    run_164();
    run_165();
    run_166();
    run_167();
    run_168();
    run_169();
    run_170();
    run_171();
    run_172();
    run_173();
    run_174();
    run_constant_0();
    run_constant_1();
    run_constant_2();
    run_constant_3();
    run_constant_4();
    run_constant_5();
    run_constant_6();
    run_constant_7();
    run_constant_8();
    run_constant_9();
    run_constant_10();
    run_constant_11();
    run_constant_12();
    run_constant_13();
    run_constant_14();
    run_constant_15();
    run_constant_16();
    run_constant_17();
    run_constant_18();
    run_constant_19();
    run_constant_20();
    run_constant_21();
    run_constant_22();
    run_constant_23();
    run_constant_24();
    run_constant_25();
    run_constant_26();
    run_constant_27();
    run_constant_28();
    run_constant_29();
    run_constant_30();
    run_splat_0();
    run_splat_1();
    run_splat_2();
    run_splat_3();
    run_splat_4();
    run_splat_5();
    run_splat_6();
    run_splat_7();
    run_splat_8();
    run_splat_9();
    run_splat_10();
    run_splat_11();
    run_splat_12();
    run_splat_13();
    run_splat_14();
    run_splat_15();
    run_splat_16();
    run_splat_17();
    run_splat_18();
    run_splat_19();
    run_splat_20();
    run_splat_21();
    run_splat_22();
    run_splat_23();
    run_splat_24();
    run_splat_25();
    run_splat_26();
    run_splat_27();
    run_splat_28();
    run_splat_29();
    run_splat_30();
    printf("%d checked, %d wrong\n", count, failed);
    return failed != 0;
}
