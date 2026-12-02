/* __builtin_elementwise_sqrt of x87 long double: no stencil, the x87
   fsqrt as clang emits it (llvm-libc's fputil::sqrt<long double> in V8's
   ieee754.cc).  x86-64 only. */
#if defined(__x86_64__)
long double g(long double x) { return __builtin_elementwise_sqrt(x); }
int main(void)
{
    volatile long double v = 2.25L;
    if (g(v) != 1.5L)
        return 1;
    volatile long double w = 2.0L;
    long double r = g(w);
    if (r * r - 2.0L > 1e-18L || r * r - 2.0L < -1e-18L)
        return 2;
    return 0;
}
#else
int main(void) { return 0; }
#endif
