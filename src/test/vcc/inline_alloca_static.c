/* A constant-size alloca in the entry block of an inlined function is a
   static object of the caller, as in clang: it outlives the inlined body.
   (clang -O2 drops stores it sees no reader for; the asm keeps them.) */
extern void abort(void);
#define INLINE static __inline__ __attribute__((always_inline))
INLINE void nothing(void) {}
INLINE char *get(char fill)
{
    nothing();
    char *p = __builtin_alloca(64);
    __builtin_memset(p, fill, 64);
    __asm__ volatile("" : : "r"(p) : "memory");
    return p;
}
INLINE char *wrap(char fill) { return get(fill); }
__attribute__((noinline)) static int use(const char *a, const char *b)
{
    volatile char x[256];
    for (int i = 0; i < 256; i++)
        x[i] = 'z';
    return a[0] + a[63] + b[0] + b[63];
}
int main(void)
{
    char *p = wrap('a');
    char *q = __builtin_alloca(64);
    __builtin_memset(q, 'b', 64);
    if (p == q || use(p, q) != 2 * 'a' + 2 * 'b')
        abort();
    char *first = 0;
    for (int i = 0; i < 100; i++) {
        char *s = get('c');
        if (!first)
            first = s;
        if (s != first)
            abort();
    }
    return 0;
}
