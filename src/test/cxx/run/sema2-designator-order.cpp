/* [ext:gnu_designated_initializers]: a designator before the one before it, and one of an element initialized already (its
   earlier initializer not evaluated); [dcl.init.list]/7: constants of a 128-bit type kept by the element's type; [dcl.array]/1:
   an enumerator as the bound; [class.mem]/6: a friend's default argument in the complete class */
typedef unsigned __int128 u128;
typedef __int128 i128;
struct S {
    int a, b, c;
};
struct Wide {
    u128 u;
    i128 i;
    int n;
    unsigned long l;
};
enum Count { three = 3 };
struct Later {
    friend int value(Later, int n = limit)
    {
        return n;
    }
    static const int limit = 7;
};
static int calls;
static int called(int v)
{
    calls++;
    return v;
}
template <bool B>
int chosen()
{
    return B ? 1 : 2;
}
int main()
{
    S s = {.b = 1, .a = 2, .c = 3};
    S t = {.a = called(4), .b = 5, .a = called(6)};
    constexpr Wide w{(i128)5, (u128)7, (i128)-3, (u128)~0ul};
    int bound[three] = {1, 2, 3};
    if (s.a != 2 || s.b != 1 || s.c != 3)
        return 1;
    if (t.a != 6 || t.b != 5 || calls != 1)
        return 2;
    if (w.n != -3 || w.l != ~0ul || w.u != 5 || w.i != 7)
        return 3;
    if (sizeof bound != 12 || bound[2] != 3)
        return 4;
    if (value(Later()) != 7 || chosen<true>() != 1 || chosen<false>() != 2)
        return 5;
    return 0;
}
