// alloca in an always_inline function: the stack is given back at the
// function's exit, as clang's inliner does with a stacksave and a
// stackrestore around the body, so a loop of calls does not grow the frame
// (4096 calls of 64 KiB would pass the stack's end).
extern "C" void *memset(void *, int, __SIZE_TYPE__);

static inline __attribute__((always_inline)) int fill(int n, int v)
{
    char *p = static_cast<char *>(__builtin_alloca(n));
    memset(p, v, n);
    return p[0] + p[n - 1];
}

static inline __attribute__((always_inline)) int branchy(int n)
{
    if (n < 0)
        return -1;
    int *q = static_cast<int *>(__builtin_alloca(n * sizeof(int)));
    for (int i = 0; i < n; i++)
        q[i] = i;
    return q[n - 1];
}

int main()
{
    volatile int n = 65536;
    int total = 0;
    for (int i = 0; i < 4096; i++)
        total += fill(n, i & 7);
    if (total != 4096 * 7)
        return 1;
    if (branchy(-1) != -1 || branchy(5) != 4)
        return 2;
    for (int i = 0; i < 4096; i++)
        if (branchy(n) != 65535)
            return 3;
    return 0;
}
