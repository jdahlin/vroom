/* 16-byte integer vector operators that SSE2 has no instruction for (unsigned
   order, <=, !=, 32-bit product, scalar on the left, unary minus) against the
   same operation lane by lane */
#define N(T) (16 / (int)sizeof(T))
#define DEFINE(NAME, T, SIGNED_OF)                                             \
    typedef T NAME##_t __attribute__((vector_size(16)));                       \
    typedef SIGNED_OF NAME##_s __attribute__((vector_size(16)));               \
    static __attribute__((noinline)) NAME##_s NAME##_lt(NAME##_t a,            \
                                                        NAME##_t b)            \
    {                                                                          \
        return a < b;                                                          \
    }                                                                          \
    static __attribute__((noinline)) NAME##_s NAME##_le(NAME##_t a,            \
                                                        NAME##_t b)            \
    {                                                                          \
        return a <= b;                                                         \
    }                                                                          \
    static __attribute__((noinline)) NAME##_s NAME##_gt(NAME##_t a,            \
                                                        NAME##_t b)            \
    {                                                                          \
        return a > b;                                                          \
    }                                                                          \
    static __attribute__((noinline)) NAME##_s NAME##_ge(NAME##_t a,            \
                                                        NAME##_t b)            \
    {                                                                          \
        return a >= b;                                                         \
    }                                                                          \
    static __attribute__((noinline)) NAME##_s NAME##_ne(NAME##_t a,            \
                                                        NAME##_t b)            \
    {                                                                          \
        return a != b;                                                         \
    }                                                                          \
    static __attribute__((noinline)) NAME##_t NAME##_sub_s(T a, NAME##_t b)    \
    {                                                                          \
        return a - b;                                                          \
    }                                                                          \
    static __attribute__((noinline)) NAME##_t NAME##_neg(NAME##_t a)           \
    {                                                                          \
        return -a;                                                             \
    }                                                                          \
    static __attribute__((noinline)) NAME##_t NAME##_not(NAME##_t a)           \
    {                                                                          \
        return ~a;                                                             \
    }                                                                          \
    static int NAME##_check(void)                                              \
    {                                                                          \
        static const long long pick[] = {0, 1, 2, 127, 128, 255, 32767, 32768, \
                                         65535, 0x7fffffffLL, 0x80000000LL,    \
                                         0xffffffffLL, -1, -2, -128, -129};    \
        for (int i = 0; i < 16; i++)                                           \
            for (int j = 0; j < 16; j++) {                                     \
                NAME##_t a, b;                                                 \
                for (int k = 0; k < N(T); k++) {                               \
                    a[k] = (T)pick[(i + k) & 15];                              \
                    b[k] = (T)pick[(j + 3 * k) & 15];                          \
                }                                                              \
                NAME##_s lt = NAME##_lt(a, b), le = NAME##_le(a, b),           \
                         gt = NAME##_gt(a, b), ge = NAME##_ge(a, b),           \
                         ne = NAME##_ne(a, b);                                 \
                NAME##_t sb = NAME##_sub_s((T)pick[i], b),                     \
                         ng = NAME##_neg(a), nt = NAME##_not(a);               \
                for (int k = 0; k < N(T); k++) {                               \
                    if (lt[k] != -(a[k] < b[k]) || le[k] != -(a[k] <= b[k]) || \
                        gt[k] != -(a[k] > b[k]) || ge[k] != -(a[k] >= b[k]) || \
                        ne[k] != -(a[k] != b[k]))                              \
                        return 1;                                              \
                    if (sb[k] != (T)((T)pick[i] - b[k]) ||                     \
                        ng[k] != (T)-a[k] || nt[k] != (T)~a[k])                \
                        return 2;                                              \
                }                                                              \
            }                                                                  \
        return 0;                                                              \
    }
DEFINE(u8, unsigned char, signed char)
DEFINE(i8, signed char, signed char)
DEFINE(u16, unsigned short, short)
DEFINE(i16, short, short)
DEFINE(u32, unsigned, int)
DEFINE(i32, int, int)

typedef unsigned m4 __attribute__((vector_size(16)));
static __attribute__((noinline)) m4 mul(m4 a, m4 b)
{
    return a * b;
}
static __attribute__((noinline)) m4 muls(m4 a, unsigned b)
{
    return a * b;
}
static int check_mul(void)
{
    unsigned v[] = {0, 1, 3, 0xffff, 0x10001, 0x80000000u, 0xffffffffu, 12345};
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 8; j++) {
            m4 a = {v[i], v[j], v[(i + j) & 7], v[(i + 3) & 7]};
            m4 b = {v[j], v[i], v[(i + 1) & 7], v[(j + 5) & 7]};
            m4 p = mul(a, b), q = muls(a, v[j]);
            for (int k = 0; k < 4; k++)
                if (p[k] != a[k] * b[k] || q[k] != a[k] * v[j])
                    return 1;
        }
    return 0;
}
int main(void)
{
    if (u8_check() || i8_check() || u16_check() || i16_check() ||
        u32_check() || i32_check())
        return 1;
    return check_mul();
}
