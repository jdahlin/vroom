// [expr.pre.incr]/1: the value of ++ and -- on a volatile bit-field is the
// one the field holds: cut to its width and extended by its sign.
struct S {
    int g : 3;
    unsigned u : 3;
    short s;
};

int main()
{
    volatile S v = {3, 7, 32767};
    if (++v.g != -4 || v.g != -4)
        return 1;
    if (--v.g != 3 || v.g != 3)
        return 2;
    if (++v.u != 0 || v.u != 0)
        return 3;
    if (--v.u != 7 || v.u != 7)
        return 4;
    if (++v.s != -32768 || v.s != -32768)
        return 5;
    int calls = 0;
    auto next = [&]() -> volatile S & { calls++; return v; };
    int kept = ++next().g;
    if (kept != -4 || calls != 1)
        return 6;
    return 0;
}
