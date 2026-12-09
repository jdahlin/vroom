// An asm statement, asm goto and a variable length array in an always_inline
// function: one copy per call, the array's stack given back at each return.
extern "C" int printf(const char *, ...);

static inline __attribute__((always_inline)) int twice(int v)
{
    int r;
    asm("add %w0, %w1, %w1" : "=r"(r) : "r"(v));
    return r;
}

static inline __attribute__((always_inline)) int odd(int v)
{
    asm goto("tbnz %w0, #0, %l[yes]" : : "r"(v) : : yes);
    return 0;
yes:
    return 1;
}

static inline __attribute__((always_inline)) int sum(int n)
{
    int a[n];
    for (int i = 0; i < n; i++)
        a[i] = i;
    int s = 0;
    for (int i = 0; i < n; i++)
        s += a[i];
    return s;
}

int main()
{
    long total = 0;
    for (int i = 0; i < 100000; i++)
        total += sum(200 + (i & 1));
    printf("%d %d %d %d %ld\n", twice(4), twice(twice(5)), odd(3) + odd(5),
           odd(4), total);
}
