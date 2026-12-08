// What run.cpp calls, compiled by clang++.
int copies;
extern int gone;
extern "C" void *memcpy(void *to, const void *from, unsigned long n)
{
    ++copies;
    char *t = static_cast<char *>(to);
    const char *f = static_cast<const char *>(from);
    for (unsigned long i = 0; i < n; i++)
        t[i] = f[i];
    return to;
}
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
Earlier::Earlier()
{
}
struct Taker {
    Taker(Handed h);
};
Taker::Taker(Handed)
{
    throw 1;
}
