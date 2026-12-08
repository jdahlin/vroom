/* cxx-run-vflags: -fvir-cxx=only */
// builtins built as VIR: 1- and 2-byte atomics (sign extension and operand
// conversion), NaN bit patterns, the sign bit, unordered comparisons, the
// vtable pointer
extern "C" int printf(const char *, ...);

static signed char sc;
static unsigned short us;
static bool flag;

static int __attribute__((noinline)) atomics()
{
    __atomic_store_n(&sc, -3, __ATOMIC_SEQ_CST);
    int a = __atomic_load_n(&sc, __ATOMIC_SEQ_CST);
    int b = __atomic_exchange_n(&sc, -100, __ATOMIC_SEQ_CST);
    int c = __atomic_fetch_add(&sc, -100, __ATOMIC_SEQ_CST);
    int d = __atomic_add_fetch(&sc, -1, __ATOMIC_SEQ_CST);
    __atomic_store_n(&us, 65535, __ATOMIC_SEQ_CST);
    int e = __atomic_fetch_add(&us, 3, __ATOMIC_SEQ_CST);
    int f = __atomic_load_n(&us, __ATOMIC_SEQ_CST);
    __atomic_store_n(&flag, true, __ATOMIC_SEQ_CST);
    bool g = __atomic_exchange_n(&flag, false, __ATOMIC_SEQ_CST);
    printf("%d %d %d %d %d %d %d %d\n", a, b, c, d, e, f, g, flag);
    return !(a == -3 && b == -3 && c == -100 && d == 55 && e == 65535 &&
             f == 2 && g && !flag);
}

/* an operand narrower or of another kind than the object: converted to it */
static long wide = -1;
static _Atomic(long) wide_atomic = -1;
static _Atomic(double) real;

static int __attribute__((noinline)) conversions(int x)
{
    __atomic_store_n(&wide, 1, __ATOMIC_SEQ_CST);
    long a = wide;
    __c11_atomic_store(&wide_atomic, 1, __ATOMIC_SEQ_CST);
    long b = __c11_atomic_exchange(&wide_atomic, x, __ATOMIC_SEQ_CST);
    long c = __atomic_fetch_add(&wide, x, __ATOMIC_SEQ_CST);
    __c11_atomic_store(&real, 3, __ATOMIC_SEQ_CST);
    double d = __c11_atomic_load(&real, __ATOMIC_SEQ_CST);
    printf("%ld %ld %ld %ld %d\n", a, b, c, wide, static_cast<int>(d));
    return !(a == 1 && b == 1 && c == 1 && wide == -4 && d == 3);
}

static unsigned bits(float f)
{
    return __builtin_bit_cast(unsigned, f);
}

static unsigned long long bits(double d)
{
    return __builtin_bit_cast(unsigned long long, d);
}

static void __attribute__((noinline)) nans()
{
    constexpr float a = __builtin_nanf("5"), b = __builtin_nansf("5");
    constexpr double c = __builtin_nan("9"), d = __builtin_nans("9");
    printf("%x %x %llx %llx\n", bits(a), bits(b), bits(c), bits(d));
}

static void __attribute__((noinline)) compares(double x, double y, float z)
{
    printf("%d %d %d %d %d %d %d\n", __builtin_isless(x, y),
           __builtin_islessequal(x, y), __builtin_isgreater(x, y),
           __builtin_isgreaterequal(x, y), __builtin_islessgreater(x, y),
           !!__builtin_signbit(x), !!__builtin_signbit(z));
}

struct Base {
    virtual void f() {}
};

static bool __attribute__((noinline)) vtable(Base *x, Base *y)
{
    return __builtin_get_vtable_pointer(x) == __builtin_get_vtable_pointer(y);
}

int main()
{
    int bad = atomics() + conversions(-5);
    nans();
    compares(1, 2, -0.0f);
    compares(-2, -2, 1);
    constexpr double unordered = __builtin_nan("");
    compares(unordered, 1, -1);
    Base x, y;
    printf("%d\n", vtable(&x, &y));
    return bad;
}
