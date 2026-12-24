/* Switches that only choose values: every selector around the cases, holes, ranges, both ends of the
   selector's type, signed and 64-bit selectors, results of each type, and inlined into a branch. */
extern "C" int printf(const char *, ...);
#define N [[gnu::noinline]]
N int packed(int v) { switch (v) { case 0: return 1; case 1: return 1; case 2: return 2; case 3: return 2; case 4: return 3; case 5: return 0; } return 9; }
N int negative(int v) { switch (v) { case -3: return -5; case -2: return -8; case -1: return -5; case 0: return -7; case 1: return -8; } return 0; }
N long long wide(long long v) { switch (v) { case 10: return 200; case 11: return 7; case 12: return 100; case 13: return 3; case 14: return 250; case 15: return 0; } return -1; }
N long long linear(unsigned v) { switch (v) { case 3: return 10; case 4: return 30; case 5: return 50; case 6: return 70; case 7: return 90; } return 1; }
N short falling(unsigned char v) { switch (v) { case 0: return 100; case 1: return 99; case 2: return 98; case 3: return 97; case 4: return 96; } return 1; }
N int holes(int v) { switch (v) { case 1: case 3: return 1; case 4: return 2; case 7: return 1; case 9: return 3; } return 0; }
N int ranges(int v) { switch (v) { case -5 ... -1: return 1; case 0: return 0; case 1 ... 9: return 2; case 10 ... 12: return 3; } return 5; }
N int top(unsigned v) { switch (v) { case 0xfffffffa: return 3; case 0xfffffffc: return 1; case 0xfffffffd: return 2; case 0xffffffff: return 2; } return 0; }
N int wrapped(int v) { switch (v) { case -2: return 3; case -1: return 1; case 0: return 2; case 1: return 1; case 2: return 0; } return 7; }
N const char *text(int v) { const char *a = "a", *b = "b"; switch (v) { case 0: return a; case 1: return b; case 2: return a; case 3: return b; case 4: return b; } return "none"; }
N double real(int v, double x, double y) { switch (v) { case 0: return x; case 1: return x; case 2: return y; case 3: return y; case 4: return y; } return x + y; }
N int variables(int v, int x, int y) { switch (v) { case 0: return x; case 1: return y; case 2: return x; case 3: return x; case 4: return y; } return x * y; }
N long long far(int v) { switch (v) { case 0: return 1; case 1: return 1ll << 40; case 2: return 1; case 3: return 1; case 4: return 1ll << 40; } return 5; }
N int table(int v) { switch (v) { case 0: return 1000; case 1: return 31; case 2: return 77777; case 3: return 5; case 4: return 123456; } return -1; }
N bool vowel(char c) { switch (c) { case 'a': case 'e': case 'i': case 'o': case 'u': return true; default: return false; } }
static bool is_curve(int v) { switch (v) { case 0: return false; case 1: return false; case 2: return true; case 3: return true; case 4: return true; case 5: return false; } return false; }
N int inlined(int v, int x) { if (is_curve(v)) return x * 3; return x - 1; }
struct P { int points, weight; };
static P of(int v) { switch (v) { case 0: return {1, 0}; case 1: return {1, 0}; case 2: return {2, 0}; case 3: return {2, 1}; case 4: return {3, 0}; case 5: return {0, 0}; } return {-1, -1}; }
N int pair(int v) { P p = of(v); return p.points * 100 + p.weight; }
N int walk(const unsigned char *p, int n) { int sum = 0; for (int i = 0; i < n; i++) switch (p[i]) { case 0: sum += 1; break; case 1: sum += 1; break; case 2: sum += 2; break; case 3: sum += 2; break; case 4: sum += 3; break; case 5: break; } return sum; }
int main()
{
    for (int v = -7; v < 18; v++) {
        printf("%d: %d %d %lld %lld %d %d %d %d %d\n", v, packed(v), negative(v), wide(v), linear(v), falling(v), holes(v), ranges(v), top(v), wrapped(v));
        printf("%s %g %d %lld %d %d %d\n", text(v), real(v, 1.5, -2), variables(v, 3, 4), far(v), table(v), inlined(v, 10), pair(v));
    }
    printf("%lld %lld %d %d\n", wide(0x10000000all), wide(-0x7ffffffffffffff6ll), packed(-2147483647 - 1), packed(2147483647));
    for (char c = 'a'; c <= 'z'; c++) if (vowel(c)) printf("%c", c);
    const unsigned char verbs[] = {0, 1, 1, 2, 3, 4, 5, 0, 4, 5, 9};
    printf("\n%d\n", walk(verbs, 11));
}
