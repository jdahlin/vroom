//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
/* __int128, long double and the half types, which the direct VIR builder
   passes, returns and copies (their arithmetic is not built yet) */
extern "C" int printf(const char *, ...);
typedef __int128 i128;

struct Holder {
    i128 i;
    long double l;
    _Float16 h;
};

__attribute__((noinline)) static i128 second(int, i128, i128 b)
{
    return b;
}
__attribute__((noinline)) static long double second(long double, long double b)
{
    return b;
}
__attribute__((noinline)) static _Float16 second(_Float16, _Float16 b)
{
    return b;
}
__attribute__((noinline)) static void copy(Holder &to, const Holder &from,
                                           _Float16 (&pair)[2])
{
    i128 i = second(0, from.i, from.i);
    long double l = second(from.l, from.l);
    to.i = i;
    to.l = l;
    to.h = from.h;
    pair[0] = second(from.h, from.h);
}

int main()
{
    Holder from = {(i128)-5, 2.5L, (_Float16)1.5}, to = {0, 0, 0};
    _Float16 pair[2] = {0, (_Float16)7};
    copy(to, from, pair);
    printf("%d %d %g %g %g\n", to.i == -5, to.l == 2.5L, (double)to.h,
           (double)pair[0], (double)pair[1]);
}
