// __float128 on WebAssembly: a type of its own, of long double's format
/* cxx-run-requires: os=emscripten */
extern "C" int printf(const char *, ...);

template <class T> struct Name { static constexpr const char *is = "other"; };
template <> struct Name<__float128> { static constexpr const char *is = "__float128"; };
template <> struct Name<long double> { static constexpr const char *is = "long double"; };

__attribute__((noinline)) __float128 scale(__float128 x, long double by) { return x * by; }
int which(__float128) { return 1; }
int which(long double) { return 2; }

int main()
{
    __float128 third = scale(1, 1) / 3;
    printf("%.25Lf\n", (long double)third);
    printf("%s %s\n", Name<decltype(third + 1.0L)>::is, Name<decltype(1.0L)>::is);
    printf("%d %d\n", which(third), which(1.0L));
    static_assert(sizeof third == 16 && !__is_same(__float128, long double));
    static_assert(__builtin_fabsf128(__float128(-2)) == 2);
}
