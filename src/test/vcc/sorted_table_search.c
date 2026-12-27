/* sorted-table (vir/pass/sorted-table.cpp): loops over sorted constant tables, each against
   the same loop over a table that is not constant (which the pass leaves alone), for every
   key around every element: rising and falling, unsigned and signed, 1 to 8 bytes, equal
   neighbours, a start index, a bound below the table's length, either operand order, the
   loop going on when the comparison fails; and tables that are not sorted, not constant or
   too short, which keep their loops. */
#include <stdio.h>

#define NOINLINE __attribute__((noinline))
#define COUNT(a) (sizeof(a) / sizeof(a)[0])

#define PAIR(NAME, T, KEY, FIRST, LAST, STOP, ...)                             \
    static const T NAME##_table[] = {__VA_ARGS__};                             \
    static T NAME##_copy[] = {__VA_ARGS__};                                    \
    NOINLINE static unsigned NAME(KEY v)                                       \
    {                                                                          \
        unsigned i;                                                            \
        for (i = FIRST; i < LAST; i++) {                                       \
            T e = NAME##_table[i];                                             \
            if (STOP)                                                          \
                break;                                                         \
        }                                                                      \
        return i;                                                              \
    }                                                                          \
    NOINLINE static unsigned NAME##_reference(KEY v)                           \
    {                                                                          \
        unsigned i;                                                            \
        for (i = FIRST; i < LAST; i++) {                                       \
            T e = NAME##_copy[i];                                              \
            if (STOP)                                                          \
                break;                                                         \
        }                                                                      \
        return i;                                                              \
    }

PAIR(rising, unsigned short, unsigned, 0, 20, v <= e, 3, 7, 12, 20, 33, 54, 88,
     143, 232, 376, 609, 986, 1596, 2583, 4180, 6764, 10945, 30000, 60000,
     65535)
PAIR(rising_strict, unsigned short, unsigned, 0, 20, v < e, 3, 7, 12, 20, 33,
     54, 88, 143, 232, 376, 609, 986, 1596, 2583, 4180, 6764, 10945, 30000,
     60000, 65535)
PAIR(repeats, unsigned char, unsigned, 0, 13, e >= v, 0, 0, 1, 5, 5, 5, 9, 100,
     100, 200, 255, 255, 255)
PAIR(falling, int, int, 0, 11, e <= v, 900, 500, 100, 7, 0, -1, -1, -80, -4000,
     -2000000000, -2147483647 - 1)
PAIR(signed_rising, signed char, int, 0, 9, !(e < v), -128, -100, -3, -1, 0, 1,
     50, 126, 127)
PAIR(wide, long, long, 0, 10, v <= e, -9000000000000, -5, 0, 1, 77,
     4294967296, 4294967297, 9000000000000, 9000000000001,
     9223372036854775807)
PAIR(unsigned_wide, unsigned long, unsigned long, 0, 9, v <= e, 0, 1, 77,
     4294967296, 4294967297, 9000000000000, 9223372036854775807,
     9223372036854775808ul, 18446744073709551615ul)
PAIR(from_three, unsigned, unsigned, 3, 14, v <= e, 999, 2, 1, 10, 20, 30, 40,
     50, 60, 70, 80, 90, 100, 110, 5, 4)
PAIR(odd_count, unsigned, unsigned, 0, 17, v <= e, 1, 2, 4, 8, 16, 32, 64, 128,
     256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536)
/* these keep their loops: the comparison holds again after it failed */
PAIR(unsorted, unsigned, unsigned, 0, 10, v <= e, 1, 2, 4, 8, 7, 32, 64, 128,
     256, 512)
PAIR(sorted_as_unsigned, int, int, 0, 9, v <= e, 0, 1, 2, 3, 4, 5, 6, 7, -1)
PAIR(short_table, unsigned, unsigned, 0, 4, v <= e, 1, 2, 4, 8)

static const unsigned long_index_table[] = {10, 20, 30, 40,  50,  60,
                                            70, 80, 90, 100, 110, 120};
NOINLINE static long long_index(unsigned v)
{
    long i;

    for (i = 0; i != 12; i++)
        if (long_index_table[i] > v)
            return i;
    return -1;
}

#define CHECK(NAME, T)                                                         \
    for (unsigned j = 0; j < COUNT(NAME##_table); j++)                         \
        for (int d = -2; d <= 2; d++) {                                        \
            T key = (T)(NAME##_table[j] + (T)d);                               \
            bad += NAME(key) != NAME##_reference(key);                         \
        }                                                                      \
    bad += NAME(0) != NAME##_reference(0);                                     \
    bad += NAME((T)-1) != NAME##_reference((T)-1);

int main(void)
{
    long bad = 0;

    CHECK(rising, unsigned)
    CHECK(rising_strict, unsigned)
    CHECK(repeats, unsigned)
    CHECK(falling, int)
    CHECK(signed_rising, int)
    CHECK(wide, long)
    CHECK(unsigned_wide, unsigned long)
    CHECK(from_three, unsigned)
    CHECK(odd_count, unsigned)
    CHECK(unsorted, unsigned)
    CHECK(sorted_as_unsigned, int)
    CHECK(short_table, unsigned)
    for (unsigned v = 0; v < 70000; v++)
        bad += rising(v) != rising_reference(v);
    for (unsigned v = 0; v < 140; v++) {
        long want = -1;

        if (v < 120)
            want = v / 10;
        bad += long_index(v) != want;
    }
    printf("%ld\n", bad);
    return bad != 0;
}
