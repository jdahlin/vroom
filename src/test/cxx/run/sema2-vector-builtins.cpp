/* cxx-run-requires: cpu=x86_64, os!=windows */
/* [ext:clang_builtin_functions]: __builtin_elementwise_*, __builtin_reduce_*,
   __builtin_shufflevector and __builtin_convertvector (the output is
   clang's) */
extern "C" int printf(const char *, ...);
typedef int v4 __attribute__((vector_size(16)));
typedef float f4 __attribute__((vector_size(16)));
typedef double d2 __attribute__((vector_size(16)));
typedef int v8 __attribute__((vector_size(32)));
typedef unsigned char c16 __attribute__((vector_size(16)));
typedef short s8 __attribute__((vector_size(16)));
typedef signed char sc16 __attribute__((vector_size(16)));
typedef unsigned short us8 __attribute__((vector_size(16)));
typedef long long l2 __attribute__((vector_size(16)));
typedef unsigned long long ul2 __attribute__((vector_size(16)));
typedef unsigned u4 __attribute__((vector_size(16)));
typedef bool b8 __attribute__((ext_vector_type(8)));
template <class T> __attribute__((noinline)) void show(const char *n, T v)
{
    printf("%s:", n);
    for (unsigned i = 0; i < sizeof(T) / sizeof(v[0]); i++)
        printf(" %g", (double)v[i]);
    printf("\n");
}
template <class T> void ints(const char *n, T a, T b, T c)
{
    printf("-- %s\n", n);
    show("min", __builtin_elementwise_min(a, b));
    show("max", __builtin_elementwise_max(a, b));
    show("adds", __builtin_elementwise_add_sat(a, b));
    show("subs", __builtin_elementwise_sub_sat(a, b));
    show("pop", __builtin_elementwise_popcount(a));
    show("rev", __builtin_elementwise_bitreverse(a));
    show("fshl", __builtin_elementwise_fshl(a, b, c));
    show("fshr", __builtin_elementwise_fshr(a, b, c));
    show("clz", __builtin_elementwise_clzg(a, c));
    show("ctz", __builtin_elementwise_ctzg(a, c));
    printf("%g %g %g %g %g %g %g\n", (double)__builtin_reduce_add(a),
           (double)__builtin_reduce_mul(a), (double)__builtin_reduce_and(a),
           (double)__builtin_reduce_or(a), (double)__builtin_reduce_xor(a),
           (double)__builtin_reduce_min(a), (double)__builtin_reduce_max(a));
    auto x = a[1], y = b[1], z = c[1];
    printf("%g %g %g %g %g %g %g %g\n", (double)__builtin_elementwise_min(x, y),
           (double)__builtin_elementwise_max(x, y),
           (double)__builtin_elementwise_add_sat(x, y),
           (double)__builtin_elementwise_sub_sat(x, y),
           (double)__builtin_elementwise_fshl(x, y, z),
           (double)__builtin_elementwise_fshr(x, y, z),
           (double)__builtin_elementwise_popcount(x),
           (double)__builtin_elementwise_bitreverse(x));
}
template <class T> void flt(T a, T b)
{
    show("min", __builtin_elementwise_min(a, b));
    show("max", __builtin_elementwise_max(a, b));
    show("abs", __builtin_elementwise_abs(a));
    show("sqrt", __builtin_elementwise_sqrt(b));
    auto x = a[0], y = b[1];
    printf("%g %g %g\n", (double)__builtin_elementwise_min(x, y),
           (double)__builtin_elementwise_abs(x),
           (double)__builtin_elementwise_sqrt(y));
}
template <int I, int J, int K, int L> v4 sh(v4 a, v4 b)
{
    return __builtin_shufflevector(a, b, I, J, K, L);
}

volatile int one = 1;
int main()
{
    b8 no_lane = __builtin_convertvector((v8){0}, b8);
    int o = one;
    ints<v4>("v4", (v4){1, -2147483647 - 1, 3, 2147483647}, (v4){o, -1, 5, 1},
             (v4){1, 2, 33, 31});
    ints<u4>("u4", (u4){0, 7, 0xfffffff0u, 1u << 31}, (u4){1, 9, 0x20, 5},
             (u4){1, 2, 33, 31});
    ints<s8>("s8", (s8){1, -32768, 32767, 0, 5, 6, 7, 8},
             (s8){1, -1, 2, 0, -5, 1, 1, (short)o},
             (s8){1, 17, 3, 0, 15, 16, 2, 2});
    ints<us8>("us8", (us8){1, 65535, 3, 0, 5},
              (us8){1, 2, 4, (unsigned short)o}, (us8){1, 17, 3, 0, 15});
    ints<sc16>("sc16", (sc16){1, -128, 127, 0, 5, 6},
               (sc16){1, -1, (signed char)o, 0, -5}, (sc16){1, 9, 3});
    ints<c16>("c16", (c16){1, 255, 127, 0, 5, 6},
              (c16){1, 2, (unsigned char)o, 0, 250}, (c16){1, 9, 3});
    ints<l2>("l2", (l2){1, -9223372036854775807LL - 1}, (l2){5, -o},
             (l2){65, 3});
    ints<ul2>("ul2", (ul2){1, ~0ull}, (ul2){5, (unsigned long long)o},
              (ul2){65, 3});
    ints<v8>("v8", (v8){1, -2, 3, 4, 5, 6, 7, 8}, (v8){8, 7, 6, 5, 4, 3, 2, o},
             (v8){1, 2, 3, 4, 5, 6, 7, 8});
    flt<f4>((f4){1, -2, 3.5f, 4}, (f4){(float)o, 2, 4, 9});
    flt<d2>((d2){1, -2}, (d2){(double)o, 2});
    v4 a = {1, 2, 3, 4}, b = {5, 6, 7, o};
    show("sh", sh<3, 2, 1, 0>(a, b));
    show("sh", sh<0, 4, 1, 5>(a, b));
    show("sh", sh<0, 1, 6, 7>(a, b));
    show("sh", sh<2, 3, 0, 1>(a, b));
    show("sh2", __builtin_shufflevector(a, b, 5, 1));
    show("sh8", __builtin_shufflevector(a, b, 0, 1, 2, 3, 4, 5, 6, 7));
    show("sh1", __builtin_shufflevector(a, b, 7, 6, 1, 2));
    c16 c = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    show("cs", __builtin_shufflevector(c, c, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6,
                                       5, 4, 3, 2, 1, 0));
    show("cv", __builtin_convertvector(
                   __builtin_shufflevector(c, c, 0, 1, 2, 3, 4, 5, 6, 7), us8));
    show("cvf", __builtin_convertvector(a, f4));
    show("cvi", __builtin_convertvector((f4){1.5f, -2.5f, 3, 4}, v4));
    b8 q = __builtin_convertvector((v8){1, 1, 1, 1, 1, 1, 1, 1}, b8),
       q2 = __builtin_convertvector((v8){1, 0, 1, o}, b8);
    printf("%d %d %d %d %d %d\n", __builtin_reduce_and(q),
           __builtin_reduce_and(q2), __builtin_reduce_or(q2),
           __builtin_reduce_xor(q2), __builtin_reduce_or(no_lane),
           __builtin_reduce_xor(q));
    v4 nt;
    __builtin_nontemporal_store(a, &nt);
    show("nt", __builtin_nontemporal_load(&nt));
    int ni;
    __builtin_nontemporal_store(o, &ni);
    printf("%d\n", ni);
}
