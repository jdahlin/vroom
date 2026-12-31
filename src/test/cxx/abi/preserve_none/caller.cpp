//% skip when=os:emscripten why=preserve_none is refused for WebAssembly
/* abi-cxx-x86_64: also built and run for x86-64 Linux */
/* vcc-skip-win64: preserve_none is refused for Windows */
#include "shared.h"
extern "C" int printf(const char *, ...);
template <class T> NONE T sum(T a, T b, T c) { return a + 2 * b + 3 * c; }
__attribute__((noinline)) long through(First &first, Second &second, long a) { return first.name(a, -3) + second.other(a, 4); }

int main(int argc, char **)
{
    Both both;
    long k1 = argc, k2 = argc + 1, k3 = argc + 2, k5 = argc + 4;
    Member member = &Both::plain;
    Function function = added;

    printf("%ld %ld\n", through(both, both, k5), (both.*member)(k2, k3));
    printf("%ld %g\n", sum(k1, k2, k3), sum(0.5, 1.5, 2.5));
    printf("%ld\n", function(k5, k2));
}
