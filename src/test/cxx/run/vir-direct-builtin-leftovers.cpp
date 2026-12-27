//% skip when=os:emscripten why=a program without threads has no thread pointer there (no __tls_base)
//% xfail when=os:darwin bug=T-darwin-vtest
/* [ext:gnu_library_builtins], [ext:clang_builtin_functions],
   [ext:clang_atomic]: builtins with run-time operands, which the direct VIR
   builder makes itself */
#define SI __attribute__((always_inline)) static inline

struct pair {
    int a, b;
};
SI pair swapped(pair p)
{
    pair r = {p.b, p.a};
    return r;
}

struct padded {
    char c;
    int i;
    unsigned bits : 3;
};

/* (the test links no libm) */
extern "C" float nanf(const char *) { return __builtin_nanf(""); }

static int nans(const char *volatile text)
{
    float f = __builtin_nanf("0x12");
    double d = __builtin_nans("");
    if (__builtin_bit_cast(unsigned, f) != 0x7fc00012u)
        return 1;
    if (__builtin_bit_cast(unsigned long long, d) != 0x7ff4000000000000ull)
        return 2;
    if (!__builtin_isnan(__builtin_nanf(text)))
        return 3;
    return 0;
}

__attribute__((noinline)) static int classes(volatile double x, long double l)
{
    int evaluated = 0;
    if (__builtin_fpclassify(++evaluated, 10, 20, 30, 40, x) != 20 ||
        evaluated != 1)
        return 1;
    if (__builtin_fpclassify(0, 1, 2, 3, 4, x - x) != 4)
        return 2;
    if (__builtin_isinf_sign(-x / 0.0) != -1 || __builtin_isinf_sign(x) != 0)
        return 3;
    if (__builtin_fabsl(-l) != l || __builtin_iszero(l))
        return 4;
    return 0;
}

__attribute__((noinline)) static int counts(unsigned __int128 w)
{
    if (__builtin_ctzg(w) != 100 || __builtin_clzg(w) != 27 ||
        __builtin_popcountg(w) != 1)
        return 1;
    return __builtin_ctzg(w - w, -1) != -1;
}

static int atomics()
{
    double d = 1.5, was = 0, next = 2.5;
    __atomic_exchange(&d, &next, &was, 5);
    if (was != 1.5 || d != 2.5)
        return 1;
    short s = 7;
    if (__sync_val_compare_and_swap(&s, 7, -2) != 7 || s != -2)
        return 2;
    if (!__sync_bool_compare_and_swap(&s, -2, 3) || s != 3)
        return 3;
    if (__sync_sub_and_fetch(&s, 5) != -2 || __sync_fetch_and_add(&s, 1) != -2)
        return 4;
    if (__atomic_sub_fetch(&s, 1, 5) != -2 || __atomic_fetch_sub(&s, 1, 5) != -2)
        return 5;
    char text[8];
    char *p = text;
    if (__atomic_add_fetch(&p, 3, 5) != text + 3)
        return 6;
    static _Atomic(int *) q;
    int ints[4];
    __c11_atomic_init(&q, ints);
    __c11_atomic_fetch_add(&q, 3, 5);
    if (__c11_atomic_fetch_sub(&q, 1, 5) != ints + 3 ||
        __c11_atomic_load(&q, 5) != ints + 2)
        return 7;
    return 0;
}

static int padding()
{
    padded p;
    __builtin_memset(&p, 0xff, sizeof p);
    p.c = 1;
    p.i = 2;
    p.bits = 5;
    __builtin_clear_padding(&p);
    unsigned char *bytes = (unsigned char *)&p;
    const unsigned char expected[12] = {1, 0, 0, 0, 2, 0, 0, 0, 5};
    return __builtin_memcmp(bytes, expected, sizeof p) != 0;
}

static __thread int local;

int main()
{
    if (nans("5"))
        return 1;
    if (classes(2.0, 3.0L))
        return 2;
    if (counts((unsigned __int128)1 << 100))
        return 3;
    if (atomics())
        return 4;
    if (padding())
        return 5;
    char *thread = (char *)__builtin_thread_pointer();
    local = 9;
#ifndef __APPLE__ /* (TPIDR_EL0 is not the thread's block there, and may be 0) */
    if (!thread || (char *)&local - thread > 1 << 20 ||
        thread - (char *)&local > 1 << 20)
        return 6;
#endif
    (void)thread;
    pair q = swapped({1, 2});
    if (q.a != 2 || swapped(q).a != 1)
        return 7;
    return __builtin_ceill(2.5L) != 3.0L || __builtin_ceill(0.25L) != 1.0L;
}
