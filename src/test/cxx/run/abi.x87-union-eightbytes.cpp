/* cxx-run-requires: cpu=x86_64, os!=windows */
/* SysV x86-64 3.2.3: a union's eightbytes are classified member by member
   and merged: long double (X87, X87UP) with integers in both is two general
   registers, with doubles memory (QVariant's and harfbuzz's unions).  Each is
   called through a pointer to a function whose parameters are passed so. */
union Integers {
    long double l;
    int i[4];
};
union Doubles {
    long double l;
    double d[2];
};
struct Memory {
    long bytes[3];
};
struct Registers {
    long a, b;
};
__attribute__((noinline)) long integers(Integers x, long after)
{
    return x.i[0] + 10 * x.i[2] + 100 * after;
}
__attribute__((noinline)) long doubles(Doubles x, long after)
{
    return static_cast<long>(x.d[0] + 10 * x.d[1]) + 100 * after;
}
__attribute__((noinline)) Integers returned()
{
    Integers x;
    x.i[0] = 1;
    x.i[1] = 0;
    x.i[2] = 2;
    x.i[3] = 0;
    return x;
}
template <class To, class From> To *as(From *volatile f)
{
    return reinterpret_cast<To *>(f);
}

int main()
{
    if (as<long(long, long, long)>(integers)(1, 2, 3) != 321)
        return 1;
    Memory m;
    __builtin_memset(&m, 0, sizeof m);
    double two[2] = {1, 2};
    __builtin_memcpy(&m, two, sizeof two);
    if (as<long(long, Memory)>(doubles)(3, m) != 321)
        return 2;
    Registers r = as<Registers()>(returned)();
    return r.a == 1 && r.b == 2 ? 0 : 3;
}
