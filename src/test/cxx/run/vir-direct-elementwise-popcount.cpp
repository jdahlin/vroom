// __builtin_elementwise_popcount of a vector and of a scalar
/* cxx-run-vflags: -fvir-cxx=only */
#ifdef __x86_64__
typedef unsigned long long V2 __attribute__((vector_size(16)));
typedef unsigned char V16 __attribute__((vector_size(16)));
typedef int V4 __attribute__((vector_size(16)));
int main()
{
    V2 a = {0xffULL, 0x8000000000000001ULL};
    V2 c = __builtin_elementwise_popcount(a);
    V16 b = {0xff, 1, 3, 0x80};
    V16 d = __builtin_elementwise_popcount(b);
    V4 e = {-1, 0, 7, 0x10};
    V4 f = __builtin_elementwise_popcount(e);
    return c[0] != 8 || c[1] != 2 || d[0] != 8 || d[1] != 1 || d[2] != 2 ||
           d[3] != 1 || f[0] != 32 || f[1] != 0 || f[2] != 3 || f[3] != 1 ||
           __builtin_elementwise_popcount(0xf0fU) != 8;
}
#else
int main() { return 0; }
#endif
