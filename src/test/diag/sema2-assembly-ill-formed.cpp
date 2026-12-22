/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: asm statements clang rejects */
struct Bits { int f : 3; };
const int k = 1;
int g();
void f0(int v, Bits b)
{
    asm("" : "r"(v));
}
void f1(int v, Bits b)
{
    asm("" : "=r"(1 + v));
}
void f2(int v, Bits b)
{
    asm("" : "=r"(k));
}
void f3(int v, Bits b)
{
    asm("" : "=m"(b.f));
}
void f4(int v, Bits b)
{
    asm("" : : "=r"(v));
}
void f5(int v, Bits b)
{
    asm("" : : "m"(v + 1));
}
void f6(int v, Bits b)
{
    asm("" : : "r"((void)v));
}
void f7(int v, Bits b)
{
    asm("" : [a] "=r"(v) : [a] "r"(v));
}
void f8(int v, Bits b)
{
    asm goto("" : : : : nowhere);
}
void f9(int v, Bits b)
{
    asm("" : "=r"(g));
}
struct Log { ~Log(); };
void jump()
{
    asm goto("" : : : : past);
    Log l;
past:;
}
template <typename T> void t(T v) { asm("" : "=r"(v)); }
template void t<const int>(const int);
constexpr int c() { asm(""); return 1; }
constexpr int d() { if (__builtin_is_constant_evaluated()) return 2; asm(""); return 1; }
constexpr int d1 = d();
constexpr int c1 = c();
