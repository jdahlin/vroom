/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [ext:gnu_int128] __int128 and unsigned __int128 as types:
   declared, mangled as Itanium's n and o (the .symbols file has clang's
   names), and their constants of 64 bits folded; objects of them are not
   lowered yet (VIR's builder has no 128-bit scalar) */
int take(__int128 *p)
{
    return 1;
}
int take(unsigned __int128 *p)
{
    return 2;
}
int take_signed(signed __int128 *p)
{
    return 4;
}
constexpr __int128 big = 1LL << 40;
constexpr unsigned __int128 small = 3;
int high(long long v)
{
    return v >> 40;
}
int low(long long v)
{
    return v;
}
int main()
{
    __int128 *none = nullptr;
    unsigned __int128 *unsigned_none = nullptr;
    return take(none) + take(unsigned_none) + take_signed(none) +
           high(big) + low(small);
}
