/* cxx-run-flags: -std=c++20 -fsema2 */
// [ext:gnu_conditional_omitted] a ?: b: a is evaluated once, whatever it
// is, and is the result when it is true.
extern "C" int printf(const char *, ...);

static int calls;

struct Flag {
    static int made, gone;
    int value;
    Flag(int v) : value(v) { ++made; }
    Flag(const Flag &other) : value(other.value) { ++made; }
    ~Flag() { ++gone; }
    explicit operator bool() const { return value != 0; }
};
int Flag::made;
int Flag::gone;

struct Bits {
    int low : 4;
};

Flag flag(int v) { return ++calls, Flag(v); }
int number(int v) { return ++calls, v; }
int *pointer(int *p) { return ++calls, p; }

constexpr int once(int start)
{
    int i = start;
    int r = (++i ?: 99);
    return r * 100 + i;
}
static_assert(once(0) == 101);
static_assert(once(-1) == 9900);

template <class T> T either(T a, T b) { return a ?: b; }

int main()
{
    volatile int zero = 0;
    printf("%d %d %d\n", number(5) ?: 6, number(zero) ?: 6, calls);
    int x = 3;
    printf("%d %d %d\n", *(pointer(&x) ?: nullptr),
           (pointer(nullptr) ?: &x) ? 1 : 0, calls);
    int a = 0, b = 4;
    (a ?: b) = 7;
    printf("%d %d\n", a, b);
    int i = 0;
    int picked = i++ ?: ++i;
    printf("%d %d\n", picked, i);
    printf("%d %d\n", either(0, 2), either(3, 2));
    char c = 0;
    printf("%d %d\n", (int)sizeof(c ?: c), (int)sizeof('a' ?: 1));
    Bits bits{5};
    printf("%d\n", bits.low ?: 9);
    {
        Flag taken = flag(1) ?: Flag(2);
        Flag other = flag(zero) ?: Flag(3);
        printf("%d %d %d\n", taken.value, other.value, calls);
    }
    printf("%d %d\n", Flag::made - Flag::gone, Flag::gone > 2);
}
