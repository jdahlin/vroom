// [dcl.type.cv]/5 assignment to a volatile long double and __int128
/* cxx-run-vflags: -fvir-cxx=only */
volatile long double ld;
volatile __int128 wide;

__attribute__((noinline)) void store(long double x, __int128 y)
{
    ld = x;
    wide = y;
}

int main()
{
    store(2.5L, (static_cast<__int128>(7) << 70) + 3);
    return !(ld == 2.5L) || wide != (static_cast<__int128>(7) << 70) + 3;
}
