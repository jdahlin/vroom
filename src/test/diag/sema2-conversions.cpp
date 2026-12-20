/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [conv.prom], [conv.integral], [conv.bool] accepted: no
   diagnostic */
char c = 1;
signed char sc = 300;
const unsigned short us = 70000;
long l = 1;
unsigned long long ull = 18446744073709551615u;
bool b = 2;
wchar_t w = 65;
char16_t c16 = 65;
char32_t c32 = 65;
char8_t c8 = 65;
int a[us];
int f(long, unsigned char);
int g()
{
    return f(c, l);
}
int v(int, ...);
int h()
{
    short s = 1;
    return v(1, s, b, c, l, &s);
}
/* [conv.prom] inside a constant expression */
const char cc = 3;
const int k1 = cc;
int a1[k1];
