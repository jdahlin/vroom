/* cxx-run-requires: cpu=x86_64, feature=avx */
// The scalar compares have 32 predicates in an AVX function, 8 in the instructions of SSE: 8 to 31 came out as
// the predicate's low three bits.
extern "C" int printf(const char *, ...);
typedef double doubles __attribute__((vector_size(16)));
typedef float floats __attribute__((vector_size(16)));
typedef long long longs __attribute__((vector_size(16)));
typedef int ints __attribute__((vector_size(16)));

static bool expected(int predicate, double a, double b)
{
    bool unordered = a != a || b != b;
    switch (predicate & 15) {
    case 0: return a == b;
    case 1: return a < b;
    case 2: return a <= b;
    case 3: return unordered;
    case 4: return !(a == b);
    case 5: return !(a < b);
    case 6: return !(a <= b);
    case 7: return !unordered;
    case 8: return unordered || a == b;
    case 9: return !(a >= b);
    case 10: return !(a > b);
    case 11: return false;
    case 12: return a < b || a > b;
    case 13: return a >= b;
    case 14: return a > b;
    default: return true;
    }
}

template <int predicate>
__attribute__((target("avx"), noinline)) bool check(double a, double b)
{
    doubles x = {a, 5}, y = {b, 6};
    floats u = {(float)a, 5}, v = {(float)b, 6};
    longs of_doubles = (longs)__builtin_ia32_cmpsd(x, y, predicate);
    ints of_floats = (ints)__builtin_ia32_cmpss(u, v, predicate);
    bool wanted = expected(predicate, a, b);
    return of_doubles[0] == -(long long)wanted && of_floats[0] == -(int)wanted;
}

template <int predicate> bool check_all()
{
    const double values[] = {1, 2, -1, __builtin_inf(), __builtin_nan("")};
    for (double a : values)
        for (double b : values)
            if (!check<predicate>(a, b)) {
                printf("predicate %d of %g and %g\n", predicate, a, b);
                return false;
            }
    if constexpr (predicate < 31)
        return check_all<predicate + 1>();
    return true;
}

int main()
{
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx"))
        return 0;
    return check_all<0>() ? 0 : 1;
}
