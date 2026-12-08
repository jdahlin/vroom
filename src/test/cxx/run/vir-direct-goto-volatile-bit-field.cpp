/* the direct lowering of a goto back over a named return object
   ([stmt.jump]/2) and of volatile bit-fields ([class.bit]), in a braced list
   too */
/* cxx-run-vflags: -fvir-cxx=only */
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
    return s.b * 100 + s.a;
}
struct Packed {
    char c;
    volatile int x : 12;
    volatile unsigned y : 4;
    volatile long long z : 40;
    volatile bool flag : 1;
};
int accesses(Packed &p, int v)
{
    p.x = v;
    p.y = 9;
    p.y += 8;
    ++p.x;
    p.z = -v;
    p.z--;
    p.flag = v;
    return p.c == 'c' && p.x == v + 1 && p.y == 1 && p.z == -v - 1 && p.flag;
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
    Packed p = {'c', 0, 0, 0, false};
    if (!accesses(p, 1000))
        return 3;
    return initialize(1) != 201;
}
