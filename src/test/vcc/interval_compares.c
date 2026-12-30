/* two compares of a number with constants, joined by && and by ||, as a branch and as a value: each two conditions,
   signed and unsigned, with constants that make the intervals touch, overlap, wrap, hold one number, all or none */
int printf(const char *, ...);
#define LEAST (-0x7fffffff - 1)
#define CONSTANTS(M, ...) M(0, __VA_ARGS__) M(1, __VA_ARGS__) M(5, __VA_ARGS__) M(-1, __VA_ARGS__) M(-5, __VA_ARGS__) M(0x7fffffff, __VA_ARGS__) M(LEAST, __VA_ARGS__)
static const long numbers[] = {0, 1, 2, 4, 5, 6, 7, -1, -2, -4, -5, -6, 0x7ffffffe, 0x7fffffff, LEAST, LEAST + 1L, 0x80000000L, 0xffffffffL, 0x7fffffffffffffffL, -0x7fffffffffffffffL - 1};
static int wrong, count;
__attribute__((noinline)) static void check(int got, int want, const char *what, int k1, int k2, long x)
{
    count++;
    if (got != want && wrong++ < 20)
        printf("%s %d %d of %ld: %d\n", what, k1, k2, x, got);
}
static volatile long hidden;
#define ONE(k2, k1, type, t1, c1, t2, c2)                                                                   \
    for (unsigned i = 0; i < sizeof numbers / sizeof *numbers; i++) {                                       \
        type x = (type)numbers[i];                                                                          \
        hidden = x;                                                                                         \
        int first = (t1)(type)hidden c1 (t1)(k1);                                                           \
        hidden = x;                                                                                         \
        int second = (t2)(type)hidden c2 (t2)(k2);                                                          \
        int both = 3, either = 3;                                                                           \
        if ((t1)x c1 (t1)(k1) && (t2)x c2 (t2)(k2)) { both = 4; hidden = 1; }                               \
        if ((t1)x c1 (t1)(k1) || (t2)x c2 (t2)(k2)) { either = 4; hidden = 2; }                             \
        check(both, 3 + (first & second), "&& " #type #c1 #t2 #c2, (int)(k1), (int)(k2), x);                \
        check(either, 3 + (first | second), "|| " #type #c1 #t2 #c2, (int)(k1), (int)(k2), x);              \
        check((t1)x c1 (t1)(k1) && (t2)x c2 (t2)(k2), first & second, "value && " #type #c1 #t2 #c2,        \
              (int)(k1), (int)(k2), x);                                                                     \
        check(!((t1)x c1 (t1)(k1)) || (t2)x c2 (t2)(k2), !first | second, "value || " #type #c1 #t2 #c2,    \
              (int)(k1), (int)(k2), x);                                                                     \
    }
#define SECOND(k1, ...) CONSTANTS2(ONE, k1, __VA_ARGS__)
#define CONSTANTS2(M, ...) M(0, __VA_ARGS__) M(1, __VA_ARGS__) M(6, __VA_ARGS__) M(-1, __VA_ARGS__) M(0x7fffffff, __VA_ARGS__) M(LEAST, __VA_ARGS__)
#define PAIR(name, type, t1, c1, t2, c2)                                                                    \
    __attribute__((noinline)) static void name(void) { CONSTANTS(SECOND, type, t1, c1, t2, c2) }
#define PAIRS(M)                                                                                            \
    M(a1, int, int, <, int, <) M(a2, int, int, >=, int, <=) M(a3, int, int, >, int, !=)                     \
    M(a4, int, int, ==, int, ==) M(a5, int, int, !=, int, !=) M(a6, int, unsigned, <, unsigned, >)          \
    M(a7, int, unsigned, <=, int, >) M(a8, int, int, <, unsigned, >=) M(a9, int, unsigned, >=, int, ==)     \
    M(b1, long, long, <, long, <) M(b2, long, long, >=, long, <=) M(b3, long, long, >, long, !=)            \
    M(b4, long, long, ==, long, ==) M(b5, long, unsigned long, <, unsigned long, >)                         \
    M(b6, long, unsigned long, <=, long, >) M(b7, long, long, <, unsigned long, >=)
PAIRS(PAIR)
int main(void)
{
#define CALL(name, ...) name();
    PAIRS(CALL)
    printf("%d wrong of %d\n", wrong, count);
    return wrong != 0;
}
