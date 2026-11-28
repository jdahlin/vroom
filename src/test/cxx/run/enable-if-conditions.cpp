/* clang's enable_if is mangled with its condition as written
   (__enable_if__(1, "") is Li1E): literals, names, operators, sizeof as
   its value, several attributes in order; -O0 symbols are clang++'s */
extern "C" int printf(const char *, ...);

#define EI(...) __attribute__((__enable_if__(__VA_ARGS__, "")))

constexpr bool yes = true;
constexpr int one = 1;
enum Named { three = 3, minus_two = -2 };
namespace N
{
constexpr bool v = true;
}
template <class T> struct trait {
    static constexpr bool value = true;
};

EI(true) int a(int x) { return x; }
EI(1) int b(int x) { return x; }
EI(1u) int c(int x) { return x; }
EI('a') int d(int x) { return x; }
EI((yes)) int e(int x) { return x; }
EI(one == 1) int f(int x) { return x; }
EI(N::v && yes) int g(int x) { return x; }
EI(trait<int>::value) int h(int x) { return x; }
EI(!false) int i(int x) { return x; }
EI(-1) int j(int x) { return x; }
EI(three) int k(int x) { return x; }
EI(minus_two) int l(int x) { return x; }
EI(yes ? 1 : 2) int m(int x) { return x; }
EI(~0 & 5 | 4 ^ 1) int n(int x) { return x; }
EI(+1 << 2 >= 1 != 0) int o(int x) { return x; }
EI(sizeof(int) == 4) int p(int x) { return x; }
EI(sizeof(int) && alignof(int)) int q(int x) { return x; }
EI(sizeof(int) + 1) int r(int x) { return x; }
EI(1) EI(yes) int s(int x) { return x; }
template <class T> EI(1) T t(T x) { return x; }

struct S {
    EI(1) S() {}
    template <class T> EI(2) S(T) {}
    EI(yes) int get() { return 20; }
    EI(3) static int of() { return 21; }
};
template <class T> struct C {
    EI(sizeof(T) > 1) int get(T) { return 22; }
};

int main()
{
    S u, w(1);
    C<int> v;
    int sum = a(1) + b(2) + c(3) + d(4) + e(5) + f(6) + g(7) + h(8) + i(9);
    sum += j(1) + k(2) + l(3) + m(4) + n(5) + o(6) + p(7) + q(8) + r(9);
    printf("%d %d %ld\n", sum, s(10), t(11L));
    printf("%d %d %d %d\n", u.get(), w.get(), S::of(), v.get(0));
    return 0;
}
