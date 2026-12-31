/* a division and a remainder by a number that is one of a few powers of two, of signed numbers of both signs and
   unsigned ones, and by one that is not always such a power */
int printf(const char *, ...);
#define CHOOSE(name, type, one, two, three)                                       \
    __attribute__((noinline)) type name(type x, int how, type *rest)              \
    {                                                                             \
        type by;                                                                  \
        if (how == 0) { by = one; } else if (how < 9) by = two; else by = three;  \
        *rest = x % by;                                                           \
        return x / by;                                                            \
    }                                                                             \
    __attribute__((noinline)) type name##_left(type size, int how)                \
    {                                                                             \
        long header = how ? 40 : 56;                                              \
        type by = how == 0 ? one : how < 9 ? two : three;                         \
        type most = (type)(sizeof(type) == 8 ? 0x7fffffffffffffffL : 0x7fffffff); \
        return (most - (type)header) / by - size;                                 \
    }
CHOOSE(i, int, 1, 2, 4)
CHOOSE(u, unsigned, 1, 0x80000000u, 16)
CHOOSE(l, long, 1, 1L << 40, 1L << 62)
CHOOSE(ul, unsigned long, 1, 1ul << 63, 8)
CHOOSE(least, int, 1, -0x7fffffff - 1, 4)
CHOOSE(other, long, 1, 6, 4)
static const long numbers[] = {0, 1, 7, -1, -7, 100, 0x7fffffff, -0x7fffffffL - 1, 0x7fffffffffffffffL, -0x7fffffffffffffffL};
#define RUN(name, type)                                                           \
    for (int n = 0; n < 10; n++)                                                  \
        for (int how = 0; how < 12; how += 4) {                                   \
            type rest, q = name((type)numbers[n], how, &rest);                    \
            hash = hash * 1000003 ^ (unsigned long)q;                             \
            hash = hash * 1000003 ^ (unsigned long)rest;                          \
            hash = hash * 1000003 ^ (unsigned long)name##_left(1, how);           \
        }                                                                         \
    printf(#name " %lx\n", hash);
int main(void)
{
    unsigned long hash = 1;
    RUN(i, int) RUN(u, unsigned) RUN(l, long) RUN(ul, unsigned long) RUN(least, int) RUN(other, long)
}
