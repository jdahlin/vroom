/* Pointers advanced by a constant each round (made from the loop counter): the values after the
   loop, a pointer read after an early step, a pointer stored each round, a step of 8 and a
   negative one, a counter that does not start at the pointer's start. */
int printf(const char *, ...);

int a[40], b[40];
long l[16];
int *volatile seen;

__attribute__((noinline)) static int walk(int n)
{
    int *p = a, *q = b + n;
    int s = 0;

    for (int i = 0; i < n; i++) {
        *p = i * 3;
        s += *++q - *p;
        seen = q;
        p++;
    }
    return s + (int)(p - a) + (int)(seen - b);
}

__attribute__((noinline)) static long wide(int n)
{
    long *p = l + 15;
    long s = 0;

    for (int i = 0; i < n; i++) {
        *p = i + 1;
        s += *p * 7;
        p--;
    }
    return s + (p - l);
}

__attribute__((noinline)) static int after(int n)
{
    int *p = a, i = 0;

    for (; i < n; i++)
        *p++ = i;
    return (int)(p - a) * 100 + p[-1];
}

int main(void)
{
    int bad = 0;

    for (int k = 0; k < 40; k++)
        b[k] = k * k;
    printf("%d %d %d\n", walk(10), walk(0), walk(5));
    printf("%ld %ld\n", wide(8), wide(0));
    printf("%d %d\n", after(7), after(1));
    return bad != 0;
}
