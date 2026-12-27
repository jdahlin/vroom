//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
/* cxx-run-flags: -std=c++20 */
/* [ext:clang_float16] __fp16: a type of _Float16's format whose arithmetic
   is float's, and which is passed to an ellipsis as a double. */
#include <stdarg.h>
extern "C" int printf(const char *, ...);

int which(float) { return 1; }
int which(double) { return 2; }
int which(int) { return 3; }
int exact(const __fp16 &) { return 1; }
int exact(const _Float16 &) { return 2; }
template <class T> struct Is { static constexpr int value = 0; };
template <> struct Is<__fp16> { static constexpr int value = 1; };
template <> struct Is<float> { static constexpr int value = 2; };
template <> struct Is<double> { static constexpr int value = 3; };

__fp16 global = 1.5;
__fp16 table[3] = {0.1, 65504, -2};
constexpr __fp16 tenth = 0.1;
static_assert(tenth != 0.1f && tenth == 0.0999755859375f);
static_assert(sizeof(__fp16) == 2 && alignof(__fp16) == 2);
static_assert(__is_same(decltype(global + global), float));
static_assert(__is_same(decltype(-global), float));
static_assert(__is_same(decltype(global * 1), float));
static_assert(__is_same(decltype(global * 1.0), double));
static_assert(__is_same(decltype(global += 1), __fp16 &));

void add(__fp16 *to, const __fp16 *a, const __fp16 *b, int n)
{
    for (int i = 0; i < n; i++)
        to[i] = a[i] + b[i];
}
double first(int n, ...)
{
    va_list list;
    va_start(list, n);
    double value = va_arg(list, double);
    va_end(list);
    return value;
}
struct Pair {
    __fp16 a, b;
};

int main()
{
    __fp16 a = global, b = 2049;
    printf("%g %g\n", a, b);
    printf("%d %d %d\n", which(a), exact(a), exact((_Float16)a));
    printf("%d %d %d %d\n", Is<__fp16>::value, Is<decltype(a + b)>::value,
           Is<decltype(+a)>::value, Is<decltype(a + 1.0)>::value);
    /* (float's arithmetic: 65504 + 65504 is no infinity) */
    __fp16 big = table[1];
    float sum = big + big;
    printf("%g %g\n", sum, (__fp16)(big + big));
    a++;
    --a;
    a += 0.25;
    a *= 2;
    printf("%g %d %d\n", a, (int)a, a > 3);
    __fp16 out[3];
    add(out, table, table, 3);
    printf("%g %g %g\n", out[0], out[1], out[2]);
    _Float16 native = a;
    b = native;
    __fp16 whole = 7;
    long double wide = b;
    __fp16 narrowed = wide;
    printf("%g %g %g\n", b, whole, narrowed);
    printf("%g\n", first(1, a));
    Pair p{1.25, 2.5}, q = p;
    printf("%g %g %g\n", q.a, q.b, a ? q.a : q.b);
    printf("%d\n", __builtin_bit_cast(unsigned short, tenth));
    return !global;
}
