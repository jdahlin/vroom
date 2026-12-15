/* binary128 and halves through VIR (SPEC-vir.md 7.6): by value, aggregates of
   long double, arithmetic, comparisons, conversions */
int printf(const char *, ...);
typedef struct { long double a, b; } pair;
__attribute__((noinline)) static pair swap(pair p) { pair r = {p.b, p.a}; return r; }
__attribute__((noinline)) static long double mad(long double a, long double b, long double c) { return a * b + c; }
__attribute__((noinline)) static _Complex long double cmul(_Complex long double a, _Complex long double b) { return a * b; }
__attribute__((noinline)) static _Float16 hmid(_Float16 a, _Float16 b) { return (a + b) / 2; }
__attribute__((noinline)) static __bf16 bsq(__bf16 a) { return a * a; }
__attribute__((noinline)) static int cmp(long double a, long double b) { return (a < b) + 2 * (a == b) + 4 * (a != b) + 8 * __builtin_isunordered(a, b); }
int main(void)
{
    pair p = swap((pair){1.5L, -2.25L});
    _Complex long double z = cmul(1.0L + 2.0iL, 3.0L - 1.0iL);
    long double big = (long double)9007199254740993ULL;
    printf("%g %g\n", (double)p.a, (double)p.b);
    printf("%g\n", (double)mad(3, 4, 0.5L));
    printf("%g %g\n", (double)__real__ z, (double)__imag__ z);
    printf("%d %d\n", big == 9007199254740993.0L, (unsigned long long)big == 9007199254740993ULL);
    printf("%g %g\n", (double)hmid(1.5f16, 2.5f16), (double)bsq(3));
    printf("%d %d %d %d\n", cmp(1, 2), cmp(2, 2), cmp(3, 2), cmp(__builtin_nanl(""), 1));
    printf("%d %d %d\n", (int)-mad(1, 1, 1), (_Bool)(-0.0L), (_Bool)(long double)__builtin_nanl(""));
    return 0;
}
/* vcc-xfail-darwin: T-darwin-vtest, compile: cannot compile function 'main': VIR: an argument or result passed as a record: kind=19 sz= */
