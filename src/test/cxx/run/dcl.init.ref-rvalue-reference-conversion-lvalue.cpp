// [dcl.init.ref]/5.3.2, /5.4.4: a conversion function that yields an lvalue
// (LLVM's Hex64, operator const uint64_t &) gives an rvalue reference no
// binding: the overload with the rvalue reference is not viable and the one
// with the const lvalue reference is called
typedef unsigned long u64;
struct Hex {
    u64 value;
    Hex(u64 v) : value(v) {}
    operator const u64 &() const { return value; }
};
struct Map {
    u64 last;
    int which;
    u64 &operator[](const u64 &k)
    {
        last = k;
        which = 1;
        return last;
    }
    u64 &operator[](u64 &&k)
    {
        last = k;
        which = 2;
        return last;
    }
};
int main()
{
    Hex h(5);
    Map m;
    m[h] = 7;
    if (m.last != 7)
        return 1;
    if (m.which != 1)
        return 2;
    m[u64(3)] = 4;
    if (m.which != 2)
        return 3;
    return 0;
}
