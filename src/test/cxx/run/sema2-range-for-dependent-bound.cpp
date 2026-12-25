/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [dcl.array], [temp.dep.type]/8: an array whose bound is a template
   parameter keeps it where a member access or a const object qualifies its
   type, and has the argument's value in the instantiation */
template <class T, int N> struct Filled {
    T b[N];
    Filled(T t)
    {
        for (T &e : b)
            e = t++;
    }
    int sum() const
    {
        int s = 0;
        for (const T &e : b)
            s = s * 10 + e;
        return s;
    }
    int through_this()
    {
        int s = 0;
        for (T e : this->b)
            s += e;
        return s;
    }
    int count() const { return sizeof(b) / sizeof(b[0]); }
    int referred()
    {
        auto &r = b;
        return sizeof(r) / sizeof(T);
    }
};

template <int N> int local()
{
    int b[N] = {4, 5};
    int s = sizeof(b) / sizeof(int);
    for (int e : b)
        s = s * 10 + e;
    return s;
}

template <class T, int N> int constant(const Filled<T, N> &f)
{
    int s = 0;
    for (T e : f.b)
        s += e;
    return s;
}

int main()
{
    Filled<int, 3> f(1);
    if (f.sum() != 123)
        return 1;
    if (f.through_this() != 6)
        return 2;
    if (f.count() != 3 || f.referred() != 3)
        return 3;
    if (local<3>() != 3450)
        return 4;
    if (constant(f) != 6)
        return 5;
    Filled<short, 5> five(2);
    if (five.sum() != 23456 || five.count() != 5)
        return 6;
    return 0;
}
