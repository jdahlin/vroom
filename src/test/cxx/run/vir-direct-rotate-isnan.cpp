/* rotates and __builtin_isnan built directly */
/* cxx-run-vflags: -fvir-cxx=only */
__attribute__((noinline)) unsigned left(unsigned v, unsigned n)
{
    return __builtin_rotateleft32(v, n);
}
__attribute__((noinline)) unsigned long long right(unsigned long long v,
                                                   unsigned long long n)
{
    return __builtin_rotateright64(v, n);
}
__attribute__((noinline)) int nan(double d)
{
    return __builtin_isnan(d);
}
double zero;
int main()
{
    if (left(0x80000001u, 1) != 3 || left(5, 0) != 5 || left(5, 32) != 5 ||
        left(1, 33) != 2)
        return 1;
    if (right(3, 1) != 0x8000000000000001ULL || right(7, 64) != 7)
        return 2;
    return !nan(zero / zero) || nan(1.0);
}
