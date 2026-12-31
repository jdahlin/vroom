/* [ext:gnu_extension_keyword]: __extension__ in the parentheses of an
   initializer begins an expression, not a parameter (arm_neon.h's macros) */
struct S {
    int v;
    explicit S(int x) : v(x) {}
};

static S global(__extension__ 5);

static int statement(int a)
{
    const S n(__extension__({
        int r = a;
        r;
    }));
    return n.v;
}

static int scalar(int a)
{
    const int n(__extension__ a);
    return n;
}

static int parenthesized(int a)
{
    S n(__extension__(a));
    return n.v;
}

static int cast(int a)
{
    S n(__extension__ S(a).v);
    return n.v;
}

static int parts(_Complex double z)
{
    const double re(__real__ z), im(__imag__ z);
    return static_cast<int>(re * 10 + im);
}

template <class T>
static int dependent(T a)
{
    const T n(__extension__({
        T r = a;
        r;
    }));
    return n;
}

int main()
{
    _Complex double z = 0;
    __real__ z = 4;
    __imag__ z = 2;
    if (global.v != 5 || statement(1) != 1 || scalar(2) != 2)
        return 1;
    if (parenthesized(3) != 3 || cast(4) != 4 || dependent(6) != 6)
        return 2;
    return parts(z) == 42 ? 0 : 3;
}
