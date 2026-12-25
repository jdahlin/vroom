/* An address computed as an integer may reach another object than the pointer it began with: a store there is seen by
   a load of that object. */
#include <stdio.h>

#define NOINLINE __attribute__((noinline))

typedef unsigned long long Address;

NOINLINE void sink(void *a, void *b)
{
    __asm__ volatile("" : : "r"(a), "r"(b) : "memory");
}

NOINLINE int local(void)
{
    int a[4], b[4];
    sink(a, b);
    long long d = (long long)b - (long long)a;
    b[1] = 1;
    *(int *)((long long)a + d + 4) = 7;
    return b[1];
}

NOINLINE int variable(void)
{
    int a[4], b[4];
    sink(a, b);
    Address at = (Address)a, d = (Address)b - at;
    b[1] = 1;
    at += d;
    *(int *)(at + 4) = 7;
    return b[1];
}

int first[4], second[4];

NOINLINE int global(long long d)
{
    second[1] = 1;
    *(int *)((long long)first + d + 4) = 7;
    return second[1];
}

/* the address as the index of a pointer's sum: d is no pointer, so nothing says the sum stays in first */
NOINLINE int indexed(Address d)
{
    second[1] = 1;
    *(int *)((char *)d + (Address)first + 4) = 7;
    return second[1];
}

NOINLINE int indexed_constant(Address d)
{
    second[1] = 1;
    *(int *)((char *)(d + 4) + (Address)first) = 7;
    return second[1];
}

NOINLINE int subscripted(Address d)
{
    second[1] = 1;
    *(int *)&((char *)d)[(Address)first + 4] = 7;
    return second[1];
}

NOINLINE int indexed_vla(Address d, int n)
{
    second[1] = 1;
    *(int *)((char(*)[n])d + (Address)first + 4) = 7;
    return second[1];
}

/* a pointer less one that was an integer (undefined in C; clang makes numbers of both) */
NOINLINE int difference(Address d)
{
    second[1] = 1;
    *(int *)((char *)&first[1] - (char *)(0 - d)) = 7;
    return second[1];
}

/* the address already in a register */
NOINLINE int assigned(Address d)
{
    Address at;
    second[1] = 1;
    *(int *)((at = (Address)first) + d + 4) = 7;
    return second[1];
}

/* writes to 2 * 64 elements from low on, which reach 3 of the array behind it: what the rounds read there, added.
   (The three products are for the simplifier to run once more behind the vectorizer, when it has factored them.) */
#define ROUNDS(low, high)                                                      \
    do {                                                                       \
        const long long n = 128;                                               \
        Address at = (Address)(low);                                           \
        (high)[3] = 0;                                                         \
        for (int j = 0; j < rounds; j++) {                                     \
            sum += (high)[3];                                                  \
            for (long long i = 0; i < n; i++)                                  \
                *(int *)(at + 4 * (Address)i) = j + 5;                         \
        }                                                                      \
        return sum + (x * 37 + y * 37 + rounds * 37);                          \
    } while (0)

NOINLINE int loop(int x, int y, int rounds)
{
    int a[64], b[64], sum = 0;
    sink(a, b);
    if ((Address)b == (Address)a + sizeof a)
        ROUNDS(a, b);
    if ((Address)a == (Address)b + sizeof b)
        ROUNDS(b, a);
    return 351; /* (the arrays are not neighbours: nothing to see) */
}

/* each round reads what the one before it wrote through the other array's address */
NOINLINE int overlap(int x, int rounds)
{
    int a[64], b[72];
    sink(a, b);
    if ((Address)b != (Address)a + sizeof a)
        return x + 32;
    b[0] = x;
    for (long long i = 0; i < rounds; i++)
        *(int *)((Address)a + 260 + 4 * (Address)i) = b[i] + 1;
    return b[32];
}

/* the same downwards, and with a step of two elements */
NOINLINE int loop_down(int x, int y, int rounds)
{
    int a[64], b[64], sum = 0;
    sink(a, b);
    Address low = (Address)a, high = (Address)b;
    if (high != low + sizeof a)
        return 351;
    b[3] = 0;
    for (int j = 0; j < rounds; j++) {
        sum += b[3];
        for (long long i = 127; i >= 0; i--)
            *(int *)(low + 4 * (Address)i) = j + 5;
    }
    return sum + (x * 37 + y * 37 + rounds * 37);
}

NOINLINE int loop_stride(int x, int y, int rounds)
{
    int a[64], b[64], sum = 0;
    sink(a, b);
    Address low = (Address)a, high = (Address)b;
    if (high != low + sizeof a)
        return 351;
    b[2] = 0;
    for (int j = 0; j < rounds; j++) {
        sum += b[2];
        for (long long i = 0; i < 64; i++)
            *(int *)(low + 8 * (Address)i) = j + 5;
    }
    return sum + (x * 37 + y * 37 + rounds * 37);
}

int main(void)
{
    int results[] = {local(),
                     variable(),
                     global((long long)second - (long long)first),
                     loop(2, 3, 4),
                     loop_down(2, 3, 4),
                     loop_stride(2, 3, 4),
                     indexed((Address)second - (Address)first),
                     indexed_constant((Address)second - (Address)first),
                     subscripted((Address)second - (Address)first),
                     indexed_vla((Address)second - (Address)first, 1),
                     assigned((Address)second - (Address)first),
                     overlap(5, 64),
                     difference((Address)second - (Address)first)};
    static const int expected[] = {7, 7, 7, 351, 351, 351, 7, 7, 7, 7, 7, 37, 7};
    int fail = 0;

    for (int i = 0; i < 13; i++)
        if (results[i] != expected[i]) {
            printf("%d: %d\n", i, results[i]);
            fail = 1;
        }
    printf("%d\n", fail);
    return fail;
}
