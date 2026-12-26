/* cxx-run-flags: -std=c++20 */
/* [ext:gnu_attributes]: which function of a set with enable_if conditions has
   an address, alone or by a target's type, and what a condition reads.  cxx-run-requires: os!=windows */
#include <stdio.h>

#define enable(...) __attribute__((enable_if(__VA_ARGS__, "")))

int one(void *) enable(0) { return 1; }
int one(int *p) enable(p) { return 2; }
int one(char *) enable(1) { return 3; }

template <class T> int made(T) enable(true) { return 4; }
template <class T> int made(T) enable(false) { return 5; }

template <int N> int by_value(int) enable(N > 2) { return 6; }

template <class T> int cast(T) { return 7; }
int cast(int *p) enable(p) { return 8; }

int literal(const char *s) enable(__builtin_constant_p(s)) { return 9; }
int literal(const char *s) { return 10; }

struct Plain {
    ~Plain() {}
};
struct Constant {
    constexpr ~Constant() {}
};
int ends() enable((Plain(), true)) { return 11; }
int ends() enable((Constant(), true)) { return 12; }

/* the condition is of no value known in the template */
int known(int n) enable(n) { return 13; }
int known(int n) { return 14; }
template <int N> int through() { return known(N) * 100 + known(1); }

int line(int at = __builtin_LINE()) enable(at == 46) { return 15; }
int line(long at = 0) { return 16; }

int main()
{
    using Other = int (*)(char *);
    using Ints = int (*)(int *);
    auto a = &one;
    __typeof__(one) *b = (__typeof__(one) *)one;
    printf("%d\n", line());
    printf("%d %d\n", a(nullptr), b(nullptr));
    printf("%d\n", ((Other)reinterpret_cast<void (*)()>(one))(nullptr));
    int (*c)(int) = made<int>;
    int (*d)(int) = by_value<3>;
    printf("%d %d\n", c(0), d(0));
    printf("%d\n", ((Ints)cast)(nullptr));
    const char *text = "b";
    printf("%d %d\n", literal("a"), literal(text));
    printf("%d %d\n", ends(), through<1>());
}
