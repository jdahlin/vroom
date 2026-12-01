/* x86-64: vectors passed and returned by value (in xmm, ymm and zmm
   registers where the target has them), the ninth on the stack, and live
   across calls, which keep no vector register */
int printf(const char *, ...);
typedef float F4 __attribute__((vector_size(16)));
typedef float F8 __attribute__((vector_size(32)));
typedef float F16 __attribute__((vector_size(64)));
static volatile int zero;
static int bad;

#define FOR(V, name, N)                                                        \
    __attribute__((noinline)) static V name##_add(V a, V b)                    \
    {                                                                          \
        return a + b;                                                          \
    }                                                                          \
    __attribute__((noinline)) static V name##_nine(                            \
        V a, V b, V c, V d, V e, V f, V g, V h, V i, int k)                    \
    {                                                                          \
        return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 + h * 8 +     \
               i * 9 + (float)k;                                                   \
    }                                                                          \
    __attribute__((noinline)) static V name##_across(V a, V b, V c, V d)       \
    {                                                                          \
        V x = a * 3, y = b * 5, z = c * 7, w = d * 11;                         \
        V s = name##_add(a, b);                                                \
        V t = name##_add(c, d);                                                \
        return x + y + z + w + s * 100 + t * 1000;                             \
    }                                                                          \
    static void name(void)                                                     \
    {                                                                          \
        V v[9];                                                                \
        for (int j = 0; j < 9; j++)                                            \
            for (int i = 0; i < N; i++)                                        \
                v[j][i] = (float)(j + i + 1 + zero);                           \
        V r = name##_nine(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7],      \
                          v[8], 4);                                            \
        V q = name##_across(v[0], v[1], v[2], v[3]);                           \
        for (int i = 0; i < N; i++) {                                          \
            float want = 4;                                                    \
            for (int j = 0; j < 9; j++)                                        \
                want += (float)(j + i + 1) * (float)(j + 1);                   \
            bad += r[i] != want;                                               \
            float a = (float)(i + 1), b = a + 1, c = a + 2, d = a + 3;         \
            bad += q[i] != a * 3 + b * 5 + c * 7 + d * 11 + (a + b) * 100 +    \
                               (c + d) * 1000;                                 \
        }                                                                      \
    }

FOR(F4, f4, 4)
FOR(F8, f8, 8)
FOR(F16, f16, 16)

int main(void)
{
    f4(), f8(), f16();
    printf("%d wrong lanes\n", bad);
    return bad != 0;
}
