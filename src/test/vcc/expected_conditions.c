/* A branch with a hint on two or three conditions joined, which an inlined function leaves as one value, is a branch on
   each (vir/pass/split-conditions.cpp).  Every way each may go, and what is done on it. */
int printf(const char *, ...);

static int both(int a, int b, int limit) { return a < limit && b != 0; }
static int either(int a, int b, int limit) { return a < limit || b != 0; }
static int in_range(const int *range, int at)
{
    return at < range[0] || (at >= range[1] && range[1] != 0);
}
static int three(int a, int b, int c) { return a > 0 && (b > 0 || c > 0); }

#define EXPECTED(name, condition, way)                                                                                 \
    __attribute__((noinline)) int name(int a, int b, int c)                                                            \
    {                                                                                                                  \
        if (__builtin_expect((condition) != 0, way))                                                                   \
            return a * 3 + b;                                                                                          \
        return c - a * 5;                                                                                              \
    }
EXPECTED(both_likely, both(a, b, c), 1)
EXPECTED(both_unlikely, both(a, b, c), 0)
EXPECTED(either_likely, either(a, b, c), 1)
EXPECTED(either_unlikely, either(a, b, c), 0)
EXPECTED(not_both, !both(a, b, c), 1)
EXPECTED(not_either, !either(a, b, c), 0)
EXPECTED(three_likely, three(a, b, c), 1)
EXPECTED(three_unlikely, three(a, b, c), 0)
EXPECTED(range_likely, in_range((const int[]){b, c}, a), 1)
EXPECTED(range_unlikely, in_range((const int[]){b, c}, a), 0)

/* in a loop, the value read by the branch alone */
__attribute__((noinline)) int count(const int *values, int length, int limit)
{
    int found = 0;
    for (int i = 0; i < length; i++)
        if (__builtin_expect(both(values[i], values[i] & 1, limit), 1))
            found += values[i];
        else
            found ^= i;
    return found;
}

int main(void)
{
    int (*const functions[])(int, int, int) = {both_likely,  both_unlikely, either_likely,  either_unlikely, not_both,
                                               not_either,   three_likely,  three_unlikely, range_likely,    range_unlikely};
    int (*const conditions[])(int, int, int) = {both, either};
    int wrong = 0;
    for (int a = -2; a <= 3; a++)
        for (int b = -2; b <= 3; b++)
            for (int c = -2; c <= 3; c++) {
                const int is_both = conditions[0](a, b, c), is_either = conditions[1](a, b, c);
                const int is_three = a > 0 ? b > 0 ? 1 : c > 0 : 0;
                const int is_range = a < b ? 1 : a >= c ? c != 0 : 0;
                const int expected[] = {is_both,    is_both,  is_either, is_either, !is_both,
                                        !is_either, is_three, is_three,  is_range,  is_range};
                for (int k = 0; k < 10; k++)
                    wrong += functions[k](a, b, c) != (expected[k] ? a * 3 + b : c - a * 5);
            }
    const int values[] = {1, 2, 3, 40, 5, 61, 7, 8, 9};
    int found = 0;
    for (int i = 0; i < 9; i++)
        found = values[i] < 10 && values[i] % 2 ? found + values[i] : found ^ i;
    wrong += count(values, 9, 10) != found;
    printf("%d wrong\n", wrong);
    return wrong != 0;
}
