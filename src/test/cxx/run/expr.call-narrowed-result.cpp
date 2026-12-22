// [conv.integral]: the result of a call narrowed to 32 bits and widened again
// before it is returned: the call is not the function's last act.  A class
// returned in two registers keeps both.  (Called through volatile pointers, so
// that nothing is folded.)
using wide = long long;
using unsigned_wide = unsigned long long;

wide identity(wide x) { return x; }
wide (*volatile call)(wide) = identity;
wide narrowed(wide x) { return static_cast<int>(call(x)); }
unsigned_wide narrowed_unsigned(wide x)
{
    return static_cast<unsigned>(call(x));
}

struct Pair {
    wide a, b;
};
Pair doubled(wide a) { return Pair{a, a * 2}; }
Pair (*volatile call_pair)(wide) = doubled;
Pair forwarded(wide a) { return call_pair(a + 1); }

struct Base {
    virtual wide value(wide x) { return x + (1ll << 40); }
};
struct Derived : Base {
    wide value(wide x) override { return x - (1ll << 40); }
};
wide through_virtual(Base &b, wide x)
{
    return static_cast<int>(b.value(x));
}

wide (*volatile narrow)(wide) = narrowed;
unsigned_wide (*volatile narrow_unsigned)(wide) = narrowed_unsigned;
Pair (*volatile forward)(wide) = forwarded;
wide (*volatile virtual_)(Base &, wide) = through_virtual;

int main()
{
    if (narrow((5ll << 32) + 7) != 7 || narrow(0xffffffffll) != -1)
        return 1;
    if (narrow_unsigned(-1) != 0xffffffffull)
        return 2;
    Pair p = forward(1ll << 33);
    if (p.a != (1ll << 33) + 1 || p.b != (1ll << 34) + 2)
        return 3;
    Base b;
    Derived d;
    if (virtual_(b, -3) != -3 || virtual_(d, 9) != 9)
        return 4;
    return 0;
}
