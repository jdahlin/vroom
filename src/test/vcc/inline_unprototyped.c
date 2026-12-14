/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* vcc-flags: -std=gnu89 -Wno-deprecated-non-prototype */
/* Calls to K&R definitions (no prototype) inlined, as clang does: the call
   passes each argument only promoted (char and short as int, float as
   double), so the copy must convert it to the parameter's type.  (widen's
   arguments are longs already: an int for a long parameter is undefined
   without a prototype, defined only once inlined.) */
int printf(const char *, ...);

int narrow(c, s, u) char c; short s; unsigned char u;
{
    return c * 1000000 + s + u;
}

int single(f) float f;
{
    return f == 0.1f; /* 0.1 as a double is not 0.1f */
}

long widen(a, b) long a; long b;
{
    return a * 4294967296L + b;
}

int pick(p, i) int *p; int i;
{
    return p[i];
}

int count(a, b) int a; int b;
{
    return a + b;
}

int main()
{
    int big = 300, neg = -1, sum = 0, arr[3] = {7, 8, 9}, i;
    float f = 0.1f;

    for (i = 0; i < 3; i++) {
        sum += narrow(big + i, 70000 + i, neg); /* 44, 4464, 255 */
        sum += single(f);
        sum += (int)(widen((long)i, (long)neg) >> 8);
        sum += pick(arr, i);
    }
    printf("%d\n", sum);
    printf("%d %d %d\n", narrow(300, 70000, -1), single(f), (int)(widen(1L, -1L) >> 32));
    /* one argument too many: not inlined, still called */
    printf("%d\n", count(1, 2, 3));
    return 0;
}
