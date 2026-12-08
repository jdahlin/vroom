// [ext:gnu_always_inline] bodies built in place of their calls: returns,
// locals destroyed on each path, nesting, `this`, references
#define INLINE __attribute__((always_inline)) inline

extern "C" int printf(const char *, ...);

static int trail;
static void note(int n)
{
    trail = trail * 10 + n;
}

struct Noted {
    int n;
    explicit Noted(int n) : n(n) {}
    ~Noted()
    {
        note(n);
    }
};

INLINE void leaves_early(bool early)
{
    Noted x(1);
    if (early)
        return;
    Noted y(2);
}

INLINE int sum_to(int n)
{
    int s = 0;
    for (int i = 0;; i++) {
        if (i > n)
            break;
        s += i;
    }
    return s;
}

INLINE int &larger(int &a, int &b)
{
    if (a > b)
        return a;
    return b;
}

struct Counter {
    int value;
    INLINE int add(int n)
    {
        value += n;
        return value;
    }
};

template <class T> INLINE T twice(const T &x)
{
    return x + x;
}

INLINE int nested(int n)
{
    return twice(sum_to(n)) + twice(n);
}

INLINE bool odd(char c)
{
    return c & 1;
}

INLINE int through(int n)
{
    Noted inside(3);
    return n;
}

static int value_of(const Noted &x)
{
    return x.n;
}

INLINE int read(const Noted &x)
{
    note(6);
    return value_of(x);
}

int main()
{
    leaves_early(true);
    leaves_early(false);
    int a = 3, b = 9;
    larger(a, b) += 1;
    Counter c = {5};
    int added = c.add(2) + c.add(3);
    int n = nested(4);
    int o = odd(3) + odd(4);
    int e = through(7) + through(0);
    int r = read(Noted(5)) + 100;
    note(8);
    printf("%d %d %d %d %d %d %d %d\n", a, b, added, n, o, e, r, trail);
    return !(a == 3 && b == 10 && added == 17 && n == 28 && o == 1 &&
             e == 7 && r == 105);
}
