/* a compare behind a branch on another compare of the same value, for each two conditions, signed and unsigned, and
   constants at the ends of both kinds of number */
int printf(const char *, ...);
#define SMALLEST (-0x7fffffff - 1)
#define EACH_CONSTANT(M, ...) M(0, __VA_ARGS__) M(1, __VA_ARGS__) M(-1, __VA_ARGS__) M(0x7fffffff, __VA_ARGS__) M(SMALLEST, __VA_ARGS__) M(SMALLEST + 1, __VA_ARGS__)
#define SECOND(k2, x, r, type2, c2) if ((type2)x c2 (type2)(k2)) r = r * 31 + 7; else r = r * 37 + 5;
#define SECONDS(x, r)                                                                          \
    EACH_CONSTANT(SECOND, x, r, int, <) EACH_CONSTANT(SECOND, x, r, int, >=)                   \
    EACH_CONSTANT(SECOND, x, r, int, >) EACH_CONSTANT(SECOND, x, r, int, <=)                   \
    EACH_CONSTANT(SECOND, x, r, unsigned, <) EACH_CONSTANT(SECOND, x, r, unsigned, >=)         \
    EACH_CONSTANT(SECOND, x, r, unsigned, >) EACH_CONSTANT(SECOND, x, r, unsigned, <=)         \
    EACH_CONSTANT(SECOND, x, r, int, ==) EACH_CONSTANT(SECOND, x, r, int, !=)
#define FIRST(name, type1, c1, k1)                                                             \
    __attribute__((noinline)) unsigned name(int x)                                             \
    {                                                                                          \
        unsigned r = 1;                                                                        \
        if ((type1)x c1 (type1)(k1)) {                                                         \
            SECONDS(x, r)                                                                      \
        } else {                                                                               \
            SECONDS(x, r)                                                                      \
            r += 1;                                                                            \
        }                                                                                      \
        return r;                                                                              \
    }                                                                                          \
    __attribute__((noinline)) unsigned name##_reference(int x)                                 \
    {                                                                                          \
        volatile int v = x;                                                                    \
        unsigned r = 1;                                                                        \
        SECONDS(v, r)                                                                          \
        if (!((type1)v c1 (type1)(k1)))                                                        \
            r += 1;                                                                            \
        return r;                                                                              \
    }
#define FIRSTS(M)                                                                              \
    M(slt0, int, <, 0) M(slt1, int, <, 1) M(slt_1, int, <, -1) M(sge5, int, >=, 5)             \
    M(sgt_1, int, >, -1) M(sle_2, int, <=, -2) M(ult1, unsigned, <, 1)                         \
    M(ult_sign, unsigned, <, SMALLEST) M(uge_sign, unsigned, >=, SMALLEST)                     \
    M(ugt_max, unsigned, >, 0x7fffffff) M(ule5, unsigned, <=, 5) M(ugt_2, unsigned, >, -2)     \
    M(eq0, int, ==, 0) M(eq_1, int, ==, -1) M(eq_small, int, ==, SMALLEST) M(ne0, int, !=, 0)
FIRSTS(FIRST)
static const int values[] = {0, 1, 2, 5, 6, -1, -2, -3, 0x7fffffff, 0x7ffffffe, SMALLEST, SMALLEST + 1, SMALLEST + 2};
int main(void)
{
    int wrong = 0;
#define CHECK(name, type1, c1, k1)                                                             \
    for (unsigned i = 0; i < sizeof values / sizeof *values; i++)                              \
        if (name(values[i]) != name##_reference(values[i]))                                    \
            wrong++, printf(#name " of %d\n", values[i]);
    FIRSTS(CHECK)
    printf("%d wrong\n", wrong);
    return wrong != 0;
}
