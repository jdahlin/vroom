/* search-loops (vir/pass/search-loops.cpp), loops of rounds: four elements a round and a count
   of rounds, then the rest, as libstdc++'s std::find is written.  int, short and char
   elements, from every alignment, the key at every index and absent, bytes in front of the
   array that are the key, an array at an odd address, the key in a slot (its address taken),
   and a round of three elements, which the pass leaves alone. */
#include <stdio.h>
#include <string.h>

#define NOINLINE __attribute__((noinline))

#define FIND4(NAME, T, KEY)                                                    \
    NOINLINE static const T *NAME(const T *first, const T *last, T key)        \
    {                                                                          \
        long trips = (last - first) >> 2;                                      \
        for (; trips > 0; --trips) {                                           \
            if (*first == KEY)                                                 \
                return first;                                                  \
            ++first;                                                           \
            if (*first == KEY)                                                 \
                return first;                                                  \
            ++first;                                                           \
            if (*first == KEY)                                                 \
                return first;                                                  \
            ++first;                                                           \
            if (*first == KEY)                                                 \
                return first;                                                  \
            ++first;                                                           \
        }                                                                      \
        for (; first != last; ++first)                                         \
            if (*first == KEY)                                                 \
                return first;                                                  \
        return last;                                                           \
    }

FIND4(find_int, int, key)
FIND4(find_short, short, key)
FIND4(find_char, signed char, key)
FIND4(find_unsigned_char, unsigned char, key)

/* the key read from its slot in every test */
NOINLINE static const int *find_slot(const int *first, const int *last, int key)
{
    const int *volatile keep = &key;
    long trips = (last - first) >> 2;

    (void)keep;
    for (; trips > 0; --trips) {
        if (first[0] == key)
            return first;
        if (first[1] == key)
            return first + 1;
        if (first[2] == key)
            return first + 2;
        if (first[3] == key)
            return first + 3;
        first += 4;
    }
    for (; first != last; ++first)
        if (*first == key)
            return first;
    return last;
}

NOINLINE static const int *find_three(const int *first, long trips, int key)
{
    for (; trips > 0; --trips) {
        if (first[0] == key)
            return first;
        if (first[1] == key)
            return first + 1;
        if (first[2] == key)
            return first + 2;
        first += 3;
    }
    return first;
}

#define CHECK(NAME, T, BUFFER, OFFSETS, LIMIT)                                 \
    for (int offset = 0; offset < OFFSETS; offset++) {                         \
        T *a = BUFFER + 40 + offset;                                           \
        for (long n = 0; n <= LIMIT; n++) {                                    \
            for (long j = -40; j < n + 40; j++)                                \
                a[j] = (T)99;                                                  \
            for (long j = 0; j < n; j++)                                       \
                a[j] = (T)(j % 90 + 1);                                        \
            for (long j = 0; j < n; j++) {                                     \
                long want = j;                                                 \
                if (j >= 90)                                                   \
                    want = j % 90;                                             \
                bad += NAME(a, a + n, (T)(j % 90 + 1)) != a + want;            \
            }                                                                  \
            bad += NAME(a, a + n, (T)98) != a + n;                             \
            /* the key in front of the array and after it */                   \
            bad += NAME(a, a + n, (T)99) != a + n;                             \
            for (long j = 0; j < n; j += 5) {                                  \
                T old = a[j];                                                  \
                a[j] = (T)99;                                                  \
                bad += NAME(a, a + n, (T)99) != a + j;                         \
                a[j] = old;                                                    \
            }                                                                  \
        }                                                                      \
    }

int main(void)
{
    static int ints[300];
    static short shorts[300];
    static signed char chars[400];
    static unsigned char bytes[400];
    long bad = 0;

    CHECK(find_int, int, ints, 9, 130)
    CHECK(find_slot, int, ints, 9, 130)
    CHECK(find_short, short, shorts, 17, 130)
    CHECK(find_char, signed char, chars, 33, 200)
    CHECK(find_unsigned_char, unsigned char, bytes, 33, 200)
    /* ints at an odd address */
    {
        char raw[700];
        int *a = (int *)(void *)(raw + 1);
        int v;

        for (long j = 0; j < 150; j++) {
            v = (int)(j + 1000);
            memcpy(a + j, &v, sizeof v);
        }
        for (long j = 0; j < 150; j++)
            bad += find_int(a, a + 150, (int)(j + 1000)) != a + j;
    }
    for (long j = 0; j < 30; j++)
        ints[j] = (int)j;
    for (long j = 0; j < 30; j++)
        bad += find_three(ints, 10, (int)j) != ints + j;
    printf("%ld\n", bad);
    return bad != 0;
}
