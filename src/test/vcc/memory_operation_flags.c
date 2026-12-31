/* an operation on memory and a compare of its result with 0: each operation, width and condition, the compare as a
   branch and as a value, in front of the store and behind it */
int printf(const char *, ...);
#define NOINLINE __attribute__((noinline))
#define ONE(name, type, op, condition)                       \
    NOINLINE int name(type *p, type y, int *taken)           \
    {                                                        \
        type x = *p op y;                                    \
        *p = x;                                              \
        if (x condition 0)                                   \
            *taken += 1;                                     \
        return *taken;                                       \
    }                                                        \
    NOINLINE int name##_value(type *p, type y)               \
    {                                                        \
        return (*p = *p op y) condition 0;                   \
    }                                                        \
    NOINLINE int name##_constant(type *p)                    \
    {                                                        \
        type x = *p op 3;                                    \
        int is = x condition 0;                              \
        *p = x;                                              \
        return is ? 10 : 20;                                 \
    }
#define CONDITIONS(name, type, op)                           \
    ONE(name##_eq, type, op, ==)                             \
    ONE(name##_ne, type, op, !=)                             \
    ONE(name##_lt, type, op, <)                              \
    ONE(name##_ge, type, op, >=)                             \
    ONE(name##_le, type, op, <=)                             \
    ONE(name##_gt, type, op, >)
#define OPERATIONS(name, type)                               \
    CONDITIONS(name##_add, type, +)                          \
    CONDITIONS(name##_sub, type, -)                          \
    CONDITIONS(name##_and, type, &)                          \
    CONDITIONS(name##_or, type, |)                           \
    CONDITIONS(name##_xor, type, ^)
OPERATIONS(c, signed char)
OPERATIONS(uc, unsigned char)
OPERATIONS(s, short)
OPERATIONS(i, int)
OPERATIONS(u, unsigned)
OPERATIONS(l, long long)
static const long long values[] = {0, 1, 3, -3, -1, 7, 100, -100, 0x7ffffff0, -0x7ffffff0, 0x7ffffffffffffff0};
#define COUNT (int)(sizeof values / sizeof *values)
static unsigned long long hash;
static void note(long long x) { hash = hash * 1000003 ^ (unsigned long long)x; }
/* (an unsigned y where a signed sum would overflow is left out) */
#define RUN(name, type)                                      \
    for (int j = 0; j < COUNT; j++)                          \
        for (int k = 0; k < 8; k++) {                        \
            type m = (type)(values[j] / 2), n = m, o = m;    \
            int taken = 5;                                   \
            note(name(&m, (type)values[k], &taken));         \
            note(m);                                         \
            note(name##_value(&n, (type)values[k]));         \
            note(n);                                         \
            note(name##_constant(&o));                       \
            note(o);                                         \
        }
#define RUN_CONDITIONS(name, type)                           \
    RUN(name##_eq, type) RUN(name##_ne, type)                \
    RUN(name##_lt, type) RUN(name##_ge, type)                \
    RUN(name##_le, type) RUN(name##_gt, type)
#define RUN_OPERATIONS(name, type)                           \
    RUN_CONDITIONS(name##_add, type)                         \
    RUN_CONDITIONS(name##_sub, type)                         \
    RUN_CONDITIONS(name##_and, type)                         \
    RUN_CONDITIONS(name##_or, type)                          \
    RUN_CONDITIONS(name##_xor, type)                         \
    printf(#type " %llx\n", hash);
int main(void)
{
    RUN_OPERATIONS(c, signed char)
    RUN_OPERATIONS(uc, unsigned char)
    RUN_OPERATIONS(s, short)
    RUN_OPERATIONS(i, int)
    RUN_OPERATIONS(u, unsigned)
    RUN_OPERATIONS(l, long long)
}
