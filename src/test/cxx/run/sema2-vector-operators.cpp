/* cxx-run-requires: cpu=x86_64, os!=windows */
/* [ext:gnu_vector_size], [ext:clang_ext_vector_type]: the operators, casts,
   swizzles, conversions, constants, parameters and results of vectors of
   4 to 32 bytes, lane by lane (the output is clang's) */
extern "C" int printf(const char *, ...);
typedef int v4 __attribute__((vector_size(16)));
typedef unsigned u4 __attribute__((vector_size(16)));
typedef short s8 __attribute__((vector_size(16)));
typedef unsigned char c16 __attribute__((vector_size(16)));
typedef float f4 __attribute__((vector_size(16)));
typedef double d2 __attribute__((vector_size(16)));
typedef double d1 __attribute__((vector_size(8)));
typedef int i2 __attribute__((vector_size(8)));
typedef short sh2 __attribute__((vector_size(4)));
typedef int v8 __attribute__((vector_size(32)));
typedef float f8 __attribute__((vector_size(32)));
typedef long long l2 __attribute__((vector_size(16)));
typedef int e4 __attribute__((ext_vector_type(4)));
typedef float ef4 __attribute__((ext_vector_type(4)));
typedef int e2 __attribute__((ext_vector_type(2)));
typedef bool b8 __attribute__((ext_vector_type(8)));
template <class T> __attribute__((noinline)) void show(const char *n, T v)
{
    printf("%s:", n);
    for (unsigned i = 0; i < sizeof(T) / sizeof(v[0]); i++)
        printf(" %g", (double)v[i]);
    printf("\n");
}
template <class T>
__attribute__((noinline)) void show_extended(const char *n, T v)
{
    printf("%s:", n);
    for (unsigned i = 0; i < sizeof(T) / sizeof(v[0]); i++)
        printf(" %g", (double)v[i]);
    printf("\n");
}
template <class T> __attribute__((noinline)) T id(T v)
{
    return v;
}
template <class T> void ops(T a, T b)
{
    show("add", a + b);
    show("sub", a - b);
    show("mul", a * b);
    show("div", a / b);
    show("neg", -a);
    show("eq", a == b);
    show("ne", a != b);
    show("lt", a < b);
    show("gt", a > b);
    show("le", a <= b);
    show("ge", a >= b);
    T c = a;
    c += b;
    show("+=", c);
    c *= 2;
    show("*=2", c);
    c[1] = 7;
    show("[1]", c);
    show("not", !a);
    show("land", a && b);
    show("lor", a || b);
    T d = b;
    d -= a + b;
    show("-=", d);
}
template <class T> void iops(T a, T b)
{
    show("rem", a % b);
    show("and", a & b);
    show("or", a | b);
    show("xor", a ^ b);
    show("shl", a << 1);
    show("shr", a >> 1);
    show("shl v", a << (b & 3));
    show("com", ~a);
}
v4 g = {1, 2, 3, 4};
const v4 k = {5, 6};
static f4 gf = {1.5f, 2, 3};
v4 dyn = id(g) + 1;
struct S {
    int a;
    v4 v;
    i2 w;
};
S gs = {1, {1, 2, 3, 4}, {5, 6}};
S ret(S s)
{
    s.v += 1;
    s.w[1] += 1;
    return s;
}
constexpr v4 sq(v4 a)
{
    v4 r = a;
    for (int i = 0; i < 4; i++)
        r[i] *= a[i];
    return r;
}
constexpr v4 cv = sq((v4){1, 2, 3, 4});
static_assert(cv[3] == 16);
int main()
{
    volatile int one = 1;
    ops<v4>((v4){1, 2, 3, 4}, (v4){4, one, 3, 2});
    iops<v4>((v4){1, -2, 3, 4}, (v4){4, one, 3, 2});
    ops<u4>((u4){1, 2, 3, 4000000000u}, (u4){4, 1, 3, 2});
    iops<u4>((u4){1, 2, 3, 4000000000u}, (u4){4, 1, 3, 2});
    ops<s8>((s8){1, 2, 3, 4, -5, 6, -7, 8}, (s8){4, 1, 3, 2, 1, 30000, 1, 1});
    iops<s8>((s8){1, 2, 3, 4, -5, 6, -7, 8}, (s8){4, 1, 3, 2, 1, 30000, 1, 1});
    ops<c16>((c16){1, 2, 3, 4, 250, 6, 200, 8, 1, 1, 1, 1, 1, 1, 1, 1},
             (c16){4, 1, 3, 2, 1, 1, 1, 1, 1, 1, 1, 1, 9, 9, 9, 9});
    iops<c16>((c16){1, 2, 3, 4, 250, 6, 200, 8, 1, 1, 1, 1, 1, 1, 1, 1},
              (c16){4, 1, 3, 2, 1, 1, 1, 1, 1, 1, 1, 1, 9, 9, 9, 9});
    ops<f4>((f4){1, 2, 3.5f, 4}, (f4){4, 1, 3.5f, 2});
    ops<d2>((d2){1, 2.25}, (d2){4, 1});
    ops<i2>((i2){1, 2}, (i2){4, 1});
    iops<i2>((i2){1, 2}, (i2){4, 1});
    ops<sh2>((sh2){1, 2}, (sh2){4, 1});
    ops<v8>((v8){1, 2, 3, 4, 5, 6, 7, 8}, (v8){4, 1, 3, 2, 1, 1, 1, 1});
    iops<v8>((v8){1, 2, 3, 4, 5, 6, 7, 8}, (v8){4, 1, 3, 2, 1, 1, 1, 1});
    ops<f8>((f8){1, 2, 3, 4, 5, 6, 7, 8}, (f8){4, 1, 3, 2, 1, 1, 1, 1});
    ops<l2>((l2){1, -2}, (l2){4, 1});
    iops<l2>((l2){1, -2}, (l2){4, 1});
    show("id", id<d1>((d1){2.5}));
    show("id", id<i2>((i2){1, 2}));
    show("id", id<v8>((v8){1, 2, 3, 4, 5, 6, 7, 8}));
    show("g", g);
    show("k", (v4)k);
    show("gf", gf);
    show("dyn", dyn);
    S s = ret(gs);
    show("s", s.v);
    show("w", s.w);
    show("cv", (v4)cv);
    e4 e = {1, 2, 3, 4};
    show_extended("e.xyzw", e.wzyx);
    show_extended("xy", e.xy);
    show_extended("lo", e.lo);
    show_extended("odd", e.odd);
    printf("%d %d\n", e.x, e.w);
    e.y = 9;
    show_extended("e", e);
    e4 q = 3;
    show_extended("splat", q + e);
    show_extended("e<", e < 3);
    show_extended("e*", 2 * e);
    ef4 ff = {1, 2, 3, 4};
    ff *= 1.5f;
    show_extended("ff", ff);
    show_extended("cv", __builtin_convertvector(ff, e4));
    show("cf", __builtin_convertvector((v4){1, 2, 3, -4}, f4));
    f4 bits = (f4)(v4){0x3f800000, 0x40000000};
    show("bits", bits);
    long long ll = (long long)(i2){1, 2};
    printf("%lld\n", ll);
    i2 fb = (i2)ll;
    show("fb", fb);
    e4 m = {1, 0, -1, 4};
    v4 less = g < k;
    show("sel", less ? g : k);
    b8 b = __builtin_convertvector((v8){1, 0, 1, 1, 0, 0, 0, 1}, b8);
    printf("%d %d %d\n", (int)b[0], (int)b[1], (int)b[7]);
    int i = 2;
    g[i]++;
    ++g[i - 1];
    g[0] += 5;
    show("g", g);
    v4 *p = &g;
    (*p)[3] = 1;
    show("g", g);
    v4 t = one ? g : k;
    show("t", t);
    t = (one, g);
    show("t", t);
    const int &r = g[2];
    printf("%d\n", r);
    S arr[2] = {{1, {1, 2, 3, 4}, {1, 2}}, {2, {5, 6, 7, 8}, {3, 4}}};
    S y = arr[one];
    y.v = y.v * y.v;
    show("y", y.v);
    arr[0] = y;
    show("a0", arr[0].v);
    v4 z{};
    show("z", z);
    show("z2", v4());
}
