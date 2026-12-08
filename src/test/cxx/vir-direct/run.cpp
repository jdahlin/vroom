// The direct builder's regressions that need x86-64, exceptions or a second
// definition of memcpy: built by vpp -fvir-cxx=only, linked by clang++ with
// other.cpp and run (bench/vcc-vir-x86.py).  Exit status: the failed check.
extern "C" void *memcpy(void *, const void *, unsigned long);
extern int copies;

union Overlap {
    volatile unsigned long long a : 40;
    volatile unsigned b : 1;
};
unsigned long long read_wide(Overlap *u)
{
    return u->a;
}
void write_wide(Overlap *u, unsigned long long v)
{
    u->a = v;
}

void multiply(_Atomic(signed char) *x, int factor)
{
    *x *= factor;
}
void multiply_short(_Atomic(short) *x, int factor)
{
    *x *= factor;
}

int gone;
struct [[clang::trivial_abi]] Handed {
    int v;
    Handed(int v) : v(v)
    {
    }
    Handed(const Handed &o) : v(o.v)
    {
    }
    ~Handed()
    {
        ++gone;
    }
};
struct Earlier {
    Earlier();
};
struct Taker {
    Taker(Handed h);
};
struct Inherits : Earlier, Taker {
    using Taker::Taker;
};

void copy8(void *to, const void *from)
{
    memcpy(to, from, 8);
}

bool throws()
{
    try {
        Inherits made(Handed(1));
    } catch (...) {
        return true;
    }
    return false;
}

int main()
{
    static Overlap u;
    write_wide(&u, 0xab00000100ULL);
    if (read_wide(&u) != 0xab00000100ULL)
        return 1;
    _Atomic(signed char) c = -1;
    multiply(&c, 1);
    if (c != -1)
        return 2;
    _Atomic(short) s = -300;
    multiply_short(&s, 2);
    if (s != -600)
        return 3;
    if (!throws())
        return 4;
    if (gone != 1)
        return 5;
    char from[8] = "seven!!", to[8];
    int before = copies;
    copy8(to, from);
    if (copies != before + 1 || to[0] != 's')
        return 6;
    return 0;
}
