/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: os!=windows */
/* (Microsoft's names have no condition: overloads that differ in one alone are refused) */
/* [ext:gnu_attributes] clang's enable_if: which function a call chooses by
   the values of its arguments, of members, constructors, conversions,
   templates and default arguments; and whose address may be taken */
extern "C" int printf(const char *, ...);

#define IF(...) __attribute__((enable_if(__VA_ARGS__, "")))

static int failures = 0;
static void check(const char *what, int got, int wanted)
{
    if (got != wanted) {
        printf("%s: %d, not %d\n", what, got, wanted);
        failures++;
    }
}

constexpr int length(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

/* a condition that holds, that does not, that is not constant */
int kind(int)
{
    return 0;
}
int kind(int n) IF(n == 1)
{
    return n;
}
int kind(int n) IF(n > 10) IF(n < 20)
{
    return 100 + n;
}

/* more conditions, the first ones alike, are better */
int more(int n) IF(n > 0)
{
    return n;
}
int more(int n) IF(n > 0) IF(n > 5)
{
    return -n;
}

/* the converted arguments and the defaults are what is tested */
int narrow(signed char c) IF(c == -1)
{
    return c;
}
int narrow(...)
{
    return 7;
}
int with_default(int a, int b = 3) IF(a + b == 5)
{
    return a * b;
}
int with_default(int a, ...)
{
    return a;
}

/* a reference, a string, a class */
struct Pair {
    int a, b;
};
int text(const char *s) IF(length(s) == 3)
{
    return s[0];
}
int text(const void *)
{
    return 0;
}
int pair(const Pair &p) IF(p.a < p.b)
{
    return p.b;
}
int pair(...)
{
    return -1;
}

struct Lock {
    int how;
    constexpr explicit Lock(int m) : how(m + 10)
    {
    }
    constexpr explicit Lock(int m) IF(m == 1) : how(1)
    {
    }
    constexpr Lock(const char *s) IF(length(s) == 2) : how(2)
    {
    }
    constexpr Lock(const void *) : how(3)
    {
    }
    int get(int n) const IF(n == 0)
    {
        return how;
    }
    int get(int n) const
    {
        return how + n;
    }
    operator int() const IF(true)
    {
        return how;
    }
    int operator()(int i) const IF(i == 4)
    {
        return i;
    }
    int operator()(int) const
    {
        return -1;
    }
    int out_of_class(int n) const IF(n == 2);
    int out_of_class(int n) const;
};
int Lock::out_of_class(int n) const
{
    return n;
}
int Lock::out_of_class(int n) const IF(n == 2)
{
    return n + how;
}
static int converted(Lock l)
{
    return l.how;
}

template <class T> struct Box {
    int fits(int n) IF(n < static_cast<int>(sizeof(T)))
    {
        return n;
    }
    int fits(int)
    {
        return -1;
    }
    template <int N> int at(int) IF(N < T(5))
    {
        return N;
    }
    template <int N> int at(int) IF(N >= T(5))
    {
        return 50;
    }
};
template <class T> int first(T v) IF(sizeof(v) == 1)
{
    return v;
}
template <class T> int first(T v) IF(sizeof(v) != 1)
{
    return v + 1;
}
template <class T> int nested(T n)
{
    return kind(1) + kind(n) + first(n);
}

/* a static constant in a condition leaves the function external */
static constexpr int limit = 3;
int bounded(int n) IF(n < limit)
{
    return n;
}
int bounded(int)
{
    return limit;
}

/* its address: only of one that is always enabled */
int address(int n) IF(n)
{
    return 1 + 0 * n;
}
int address(int) IF(true)
{
    return 2;
}
int address(int)
{
    return 3;
}

/* the object size of a parameter's value, as a fortified copy asks it */
struct Buffers {
    int before;
    char bytes[5];
    int after;
};
int closest(char *p) IF(__builtin_object_size(p, 1) == 5)
{
    return *p + 1;
}
int closest(char *p)
{
    return *p;
}

int main(int argc, char **)
{
    check("constant", kind(1), 1);
    check("false", kind(2), 0);
    check("two", kind(12), 112);
    check("second false", kind(25), 0);
    check("not constant", kind(argc), 0);
    check("more", more(6), -6);
    check("fewer", more(5), 5);
    check("converted", narrow(255 - 256), -1);
    check("ellipsis", narrow(3), 7);
    check("default", with_default(2), 6);
    check("default false", with_default(1), 1);
    check("text", text("abc"), 'a');
    check("other text", text("abcd"), 0);
    char unknown[] = "abc";
    check("array", text(unknown), 0);
    static constexpr Pair up{1, 2}, down{2, 1};
    check("pair", pair(up), 2);
    check("pair false", pair(down), -1);
    check("constructor", Lock(1).how, 1);
    check("other constructor", Lock(argc).how, 10 + argc);
    check("converting", converted("ab"), 2);
    check("other converting", converted("abc"), 3);
    const Lock l(5);
    check("member", l.get(0), 15);
    check("other member", l.get(1), 16);
    check("conversion", l, 15);
    check("call operator", l(4), 4);
    check("other call operator", l(argc), -1);
    check("out of class", l.out_of_class(2), 17);
    check("other out of class", l.out_of_class(3), 3);
    Box<short> box;
    check("box", box.fits(1), 1);
    check("box false", box.fits(2), -1);
    check("member template", box.at<4>(0), 4);
    check("other member template", box.at<5>(0), 50);
    check("template", first('\5'), 5);
    check("other template", first(5), 6);
    check("bounded", bounded(2), 2);
    check("not bounded", bounded(9), 3);
    check("nested", nested(3), 5);
    int (*chosen)(int) = address;
    check("address", chosen(1), 2);
    Buffers of = {};
    char six[6] = {};
    check("member array", closest(of.bytes), 1);
    check("into it", closest(of.bytes + 1), 0);
    check("whole array", closest(six), 0);
    check("end of an array", closest(six + 1), 1);
    return failures;
}
