/* The only call of a static function, on a path that is seldom taken, does not take the function into a caller that may
 * be inlined itself: that would be too large to be.
 *
 * Why: CPython's pymalloc_alloc, a dozen instructions and a rare call of allocate_from_new_pool, was called by malloc
 * and calloc, each with a frame of its own.
 *
 * TARGET: x86_64-linux-gnu aarch64-linux-gnu
 * LEVEL: -O2 -O3
 * NO-TEXT: first: allocate
 * NO-TEXT: second: allocate
 * TEXT: first: rare
 */
#define LIKELY(x) __builtin_expect(!!(x), 1)
extern int more(void *);
extern void g(void *, int);
static void *rare(long *s, int n)
{
    for (int i = 0; i < n; i++) {
        if (more(s))
            g(s, i);
        s[i] += n;
        g(s + 1, i);
        if (s[i] > 5)
            g(s + 2, i);
        else
            g(s + 3, n);
    }
    for (int i = 0; i < 5; i++)
        g(s, i);
    g(s, 7);
    g(s, 8);
    return s;
}
static inline void *allocate(long **u, long *s, unsigned long n)
{
    if (n == 0 || n > 512)
        return 0;
    unsigned k = (unsigned)(n - 1) >> 4;
    long *p = u[k + k];
    if (LIKELY(p != (long *)p[2])) {
        ++p[0];
        return (void *)p[1];
    }
    return rare(s, k);
}
void *first(long **u, long *s, unsigned long n)
{
    void *p = allocate(u, s, n);
    return p ? p : s;
}
void *second(long **u, long *s, unsigned long n)
{
    void *p = allocate(u, s, n * 2);
    return p ? p : u;
}
