/* [expr.const]: members of constexpr class objects of static storage
   duration read at run time. */
struct Inner { short s; unsigned u; };
struct S {
    int v;
    bool b;
    Inner in;
    double d;
    int a[2];
    int bits : 5;
};
constexpr S make(int k)
{
    return {k, true, {-3, 7u}, 1.5, {1, 2}, -9};
}
constexpr S whole = make(42);
union U { int i; float f; };
constexpr U word{5};

int local(int i)
{
    static constexpr S st = make(11);
    return st.v + st.a[i];
}

int main()
{
    volatile int one = 1;
    if (whole.v != 42 || !whole.b || whole.in.s != -3 || whole.in.u != 7u)
        return 1;
    int sum = whole.v + whole.in.s + whole.bits;
    if (sum != 30)
        return 2;
    if (word.i != 5)
        return 5;
    if (whole.d != 1.5 || whole.a[one] != 2)
        return 3;
    if (local(one) != 13)
        return 4;
    return 0;
}
