/* branches on float compares, NaN and infinity among the operands */
int printf(const char *, ...);
#define T(NAME, OP)                                                            \
    __attribute__((noinline)) int NAME##f(float a, float b)                    \
    {                                                                          \
        if (a OP b)                                                            \
            return 1;                                                          \
        return 0;                                                              \
    }                                                                          \
    __attribute__((noinline)) int NAME##d(double a, double b)                  \
    {                                                                          \
        if (!(a OP b))                                                         \
            return 0;                                                          \
        return 1;                                                              \
    }
T(eq, ==)
T(ne, !=)
T(lt, <)
T(le, <=)
T(gt, >)
T(ge, >=)
__attribute__((noinline)) int both(float a, float b, float c, float d)
{
    return a == b && c != d;
}
__attribute__((noinline)) int either(float a, float b, float c, float d)
{
    return a == b || c != d;
}
int main(void)
{
    volatile float zero = 0;
    float nan = zero / zero, inf = 1.0f / zero;
    float v[] = {0.0f, 1.0f, -1.0f, nan, inf, -inf, 1.0f};

    for (unsigned i = 0; i < 7; i++)
        for (unsigned j = 0; j < 7; j++)
            printf("%d%d%d%d%d%d %d%d%d%d%d%d %d %d\n", eqf(v[i], v[j]),
                   nef(v[i], v[j]), ltf(v[i], v[j]), lef(v[i], v[j]),
                   gtf(v[i], v[j]), gef(v[i], v[j]), eqd(v[i], v[j]),
                   ned(v[i], v[j]), ltd(v[i], v[j]), led(v[i], v[j]),
                   gtd(v[i], v[j]), ged(v[i], v[j]),
                   both(v[i], v[j], v[j], v[i]), either(v[i], v[j], v[i], v[i]));
    return 0;
}
