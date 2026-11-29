/* P1938R3 (C++23), [stmt.if]: if consteval: its substatement is taken when
   the context is manifestly constant-evaluated ([expr.const]/14) and is an
   immediate function context; if !consteval swaps the two */
/* cxx-run-flags: -std=c++23 */
consteval int twice(int x){ return 2*x; }
constexpr int f(int x){ if consteval { return twice(x); } else { return x+1; } }
constexpr int g(int x){ if !consteval { return x+10; } return x+20; }
constexpr int h(int x){ if !consteval { x++; } else { return twice(x); } return x; }
template<class T> constexpr int t(T x){ if consteval { return twice(x); } return x; }
constexpr int sw(int x){ switch(x) { case 1: if consteval { return 100; } return 200; default: return 0; } }
int gi = f(5);
int main()
{
    constexpr int a = f(1);
    int v = 1;
    static_assert(g(0) == 20);
    static_assert(h(4) == 8);
    static_assert(t(3) == 6);
    static_assert(sw(1) == 100);
    if (a != 2 || f(v) != 2 || g(v) != 11 || h(v) != 2 || t(v) != 1)
        return 1;
    if (sw(v) != 200 || gi != 10)
        return 2;
    return 0;
}
