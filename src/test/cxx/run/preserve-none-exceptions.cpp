//% skip when=os:windows why=preserve_none is refused there
/* cxx-run-flags: -std=c++20 -fexceptions */
//% skip when=os:emscripten why=preserve_none is refused for WebAssembly
/* exceptions that leave a preserve_none function, which gives its caller none of its registers back: what the caller has
   alive is in its frame, and a C function between them gives its own caller all of them */
extern "C" int printf(const char *, ...);
#define NONE __attribute__((preserve_none))
struct Failed {
    long value;
};
typedef NONE long (*Function)(long, long);
NONE long throws(long a, long b);
NONE long passes_on(long a, long b);
struct Counted {
    static int alive;
    Counted() { alive++; }
    ~Counted() { alive--; }
};
long ordinary(long a, long b, long c, long d, long e, Function function);
int Counted::alive = 0;
__attribute__((noinline)) NONE long throws(long a, long b)
{
    if (a > 2)
        throw Failed{a * 10 + b};
    return a - b;
}
NONE long passes_on(long a, long b)
{
    Counted c;
    long r = throws(a + 1, b);
    return r + throws(a, b) + a * b;
}
/* its caller has its registers back, by its return and by the unwinder */
__attribute__((noinline)) long ordinary(long a, long b, long c, long d, long e,
                                        Function function)
{
    long r = function(a, b);
    try {
        r += function(c, d);
    } catch (Failed &failed) {
        r += failed.value * 100 + a + b + c + d + e;
        if (e == 5)
            throw;
    }
    return r + a + b + c + d + e;
}
int main(int argc, char **)
{
    long k1 = argc, k2 = argc + 1, k3 = argc + 2, k4 = argc + 3, k5 = argc + 4, k6 = argc + 5;
    Function function = argc ? passes_on : throws;

    for (long i = 0; i < 4; i++) {
        try {
            printf("%ld\n", function(i, k2));
        } catch (Failed &failed) {
            printf("failed %ld: %ld %ld %ld %ld %ld %ld %ld alive %d\n", failed.value, i, k1, k2, k3, k4, k5, k6,
                   Counted::alive);
        }
        try {
            printf("%ld\n", ordinary(k1, k2, i, k3, 4 + (i == 3), throws));
        } catch (Failed &failed) {
            printf("again %ld: %ld %ld %ld %ld %ld %ld %ld\n", failed.value, i, k1, k2, k3, k4, k5, k6);
        }
    }
}
