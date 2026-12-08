/* cxx-run-vflags: -fvir-cxx=only */
/* [abi:calls] unions, packed classes and bit-fields as parameters and
   results of functions the direct builder compiles (the cross-compiler half
   is test/cxx/abi/vir_direct_aggregates) */
union Floats {
    float one;
    float two[2];
};
union Number {
    double d;
    long l;
};
struct __attribute__((packed)) Packed {
    char c;
    double d;
};
struct Bits {
    float f;
    int x : 8;
    int : 8;
    int y : 16;
};

__attribute__((noinline)) static Floats floats(Floats v)
{
    v.two[0] += 1;
    v.two[1] += 2;
    return v;
}
__attribute__((noinline)) static Number number(Number v)
{
    v.l += 3;
    return v;
}
__attribute__((noinline)) static Packed packed(Packed v)
{
    v.c = static_cast<char>(v.c + 1);
    v.d = v.d + 0.5;
    return v;
}
__attribute__((noinline)) static Bits bits(Bits v)
{
    v.x = v.x + 1;
    v.y = v.y + 2;
    return v;
}

int main()
{
    Floats f;
    f.two[0] = 1;
    f.two[1] = 2;
    f = floats(f);
    if (f.two[0] != 2 || f.two[1] != 4)
        return 1;
    Number n;
    n.l = 4;
    if (number(n).l != 7)
        return 2;
    Packed p;
    p.c = 5;
    p.d = 1.5;
    p = packed(p);
    if (p.c != 6 || p.d != 2.0)
        return 3;
    Bits b = {1.5f, 3, 4};
    b = bits(b);
    if (b.f != 1.5f || b.x != 4 || b.y != 6)
        return 4;
    return 0;
}
