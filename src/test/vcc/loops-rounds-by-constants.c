/* Rounds counted by constants: a pointer that stands still on one way round, and counters that
   wrap past their bound, have more rounds than the distance says.
   (The last five are inlined into main: their first value is a constant only there.) */
int printf(const char *, ...);
#define N __attribute__((noinline))
int left;
N int more(void) { return left-- > 0; }

N int still_then_step(const int *s)
{
    const int *p = s, *e = s + 3;
    int n = 0;
    while (p != e) {
        if (!more()) {
            n += *p;
            ++p;
            continue;
        }
        n += 100;
    }
    return n;
}

N int step_then_still(const int *s)
{
    const int *p = s, *e = s + 3;
    int n = 0;
    while (p != e) {
        if (more()) {
            n += 100;
            continue;
        }
        n += *p;
        ++p;
    }
    return n;
}

int wraps_up(void)
{
    int n = 0;
    unsigned u = 2147483000u;
    do {
        if (++n > 100)
            return n;
        u += 1000;
    } while ((int)u < 2147483600);
    return n;
}

int wraps_down(void)
{
    int n = 0;
    unsigned u = (unsigned)-2147483000;
    do {
        if (++n > 50)
            return n;
        u += -1000u;
    } while ((int)u > -2147483600);
    return n;
}

int wraps_zero(void)
{
    int n = 0;
    unsigned u = 100;
    do {
        if (++n > 50)
            return n;
        u += -7u;
    } while (u > 1);
    return n;
}

/* (these end where the distance says) */
int ends_up(void)
{
    int n = 0;
    unsigned u = 2147480000u;
    do {
        if (++n > 100)
            return n;
        u += 1000;
    } while ((int)u < 2147482600);
    return n;
}

int ends_down(void)
{
    int n = 0;
    unsigned u = 100;
    do {
        if (++n > 50)
            return n;
        u += -7u;
    } while (u > 2);
    return n;
}

int main(void)
{
    int s[] = {1, 2, 3};
    left = 5;
    printf("%d ", still_then_step(s));
    left = 5;
    printf("%d\n", step_then_still(s));
    printf("%d %d %d\n", wraps_up(), wraps_down(), wraps_zero());
    printf("%d %d\n", ends_up(), ends_down());
    return 0;
}
