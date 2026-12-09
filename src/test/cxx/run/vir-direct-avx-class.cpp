// [abi:calls] SysV x86-64: a class of one __m256i is passed and returned in a
// ymm register where the function has AVX
/* cxx-run-vflags: -fvir-cxx=only */
#ifdef __x86_64__
typedef long long V4 __attribute__((vector_size(32)));

struct Wide {
    V4 value;
};

__attribute__((target("avx2"), noinline)) Wide add(Wide a, Wide b)
{
    return {a.value + b.value};
}

__attribute__((target("avx2"))) int main()
{
    Wide a = {{1, 2, 3, 4}}, b = {{10, 20, 30, 40}};
    Wide c = add(a, b);
    return c.value[0] != 11 || c.value[1] != 22 || c.value[2] != 33 ||
           c.value[3] != 44;
}
#else
int main() { return 0; }
#endif
