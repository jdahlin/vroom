/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.init.list]/7.4 of [ext:gnu_int128] the 128-bit types: a constant
   that the target holds narrows nothing */
constexpr __int128 big = (__int128)1 << 80;
constexpr __int128 small = 1000;
constexpr unsigned __int128 ones = ~(unsigned __int128)0;

void f(__int128 w)
{
    int a{w};
    char c{small};
    unsigned long long u{ones};
    short fits{small};
    __int128 wide{-5};
    long l{wide};
    int e{big};
    double d{big};
}
