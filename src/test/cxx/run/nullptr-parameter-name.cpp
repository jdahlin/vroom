/* [temp.param]/8: the name of a std::nullptr_t template parameter is a
   prvalue of the null pointer value ([basic.fundamental]) (abseil's
   PreferredMoveParamType) */
using nt = decltype(nullptr);

template <bool B> struct flag {
    static constexpr int v = B;
};

template <nt D = nullptr> int f()
{
    nt x = D;
    int *p = D;
    int r = 0;
    if (p)
        r += 100;
    r += x == nullptr;
    r += flag<static_cast<bool>(D)>::v * 10;
    r += __is_same(decltype(D), nt) * 2;
    return r;
}

int main()
{
    if (f() != 3)
        return 1;
    return 0;
}
