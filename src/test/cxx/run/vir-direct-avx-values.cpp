// [ext:gnu_vector_size] 256-bit vectors as parameters and results in AVX
// registers (arm64: in memory)
/* cxx-run-vflags: -fvir-cxx=only */
typedef long long V4 __attribute__((vector_size(32)));
typedef double D8 __attribute__((vector_size(64)));
#ifdef __x86_64__
#define AVX __attribute__((target("avx2")))
#else
#define AVX
#endif

AVX __attribute__((noinline)) V4 add(V4 a, V4 b)
{
    return a + b;
}

AVX __attribute__((noinline)) D8 twice(D8 a)
{
    return a + a;
}

AVX int run()
{
    V4 a = {1, 2, 3, 4}, b = {10, 20, 30, 40};
    V4 c = add(a, b);
    D8 d = {1, 2, 3, 4, 5, 6, 7, 8};
    D8 e = twice(d);
    return c[0] + c[3] == 55 && e[0] + e[7] == 18;
}

int main()
{
    return !run();
}
