/* what the direct lowering declines: a goto back over a named return
   object ([stmt.jump]/2), a volatile bit-field in a braced list */
/* cxx-run-vflags: -fvir-cxx=on */
/* cxx-run-refused: make */
/* cxx-run-refused: initialize */
int made, gone;
struct Guard {
    int v;
    Guard() : v(++made)
    {
    }
    Guard(const Guard &o) : v(o.v)
    {
        ++made;
    }
    ~Guard()
    {
        ++gone;
    }
};
Guard make(int n)
{
again:;
    Guard g;
    if (n-- > 0)
        goto again;
    return g;
}
struct Bits {
    volatile int a : 3;
    int b;
};
int initialize(int v)
{
    Bits s = {v, 2};
    return s.b;
}
int main()
{
    {
        Guard g = make(3);
        if (made != 4 || gone != 3)
            return 1;
    }
    if (gone != 4)
        return 2;
    return initialize(1) != 2;
}
