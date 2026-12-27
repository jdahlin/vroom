/* cxx-run-flags: -std=c++20 */
// a call of more arguments than the register allocator places one by one: one of the last still has a register
__attribute__((noinline)) double f(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8, int a9, int a10, int a11, int a12, int a13, int a14, int a15, int a16, int a17, int a18, int a19, int a20, int a21, int a22, int a23, int a24, int a25, int a26, int a27, int a28, int a29, int a30, int a31, int a32, int a33, double d, float e) { return d * 2 + e + a0 + a33; }
struct S { const char* p; unsigned long n; }; struct St { long a, b, c; };
__attribute__((noinline)) St g(S s0, S s1, S s2, S s3, S s4, S s5, S s6, S s7, S s8, S s9, S s10, S s11, S s12, S s13, S s14, S s15, S s16, char c, char d) { return St{ (long)s0.n + (long)s16.n, c, d}; }
__attribute__((noinline)) St g1(S s0, S s1, S s2, S s3, S s4, S s5, S s6, S s7, S s8, S s9, S s10, S s11, S s12, S s13, S s14, S s15, S s16, char c, char d) { asm volatile(""); St r = g(s0, s1, s2, s3, s4, s5, s6, s7, s8, s9, s10, s11, s12, s13, s14, s15, s16, c, d); return r; }
typedef double (*F)(int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, double, float); volatile F fp = f;
__attribute__((noinline)) double k(int x, double y) { return fp(x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, y, 1.0f); }
/* (more constants than the pool of a function holds: the last are built in an integer register) */
__attribute__((noinline)) double full(int x, double y)
{
    double s = 0;
    s += 2.001 * y;
    s += 3.008 * y;
    s += 4.015 * y;
    s += 5.022 * y;
    s += 6.029 * y;
    s += 7.036 * y;
    s += 8.043 * y;
    s += 9.050 * y;
    s += 10.057 * y;
    s += 11.064 * y;
    s += 12.071 * y;
    s += 13.078 * y;
    s += 14.085 * y;
    s += 15.092 * y;
    s += 16.099 * y;
    s += 17.106 * y;
    s += 18.113 * y;
    s += 19.120 * y;
    s += 20.127 * y;
    s += 21.134 * y;
    s += 22.141 * y;
    s += 23.148 * y;
    s += 24.155 * y;
    s += 25.162 * y;
    s += 26.169 * y;
    s += 27.176 * y;
    s += 28.183 * y;
    s += 29.190 * y;
    s += 30.197 * y;
    s += 31.204 * y;
    s += 32.211 * y;
    s += 33.218 * y;
    s += 34.225 * y;
    s += 35.232 * y;
    s += 36.239 * y;
    s += 37.246 * y;
    s += 38.253 * y;
    s += 39.260 * y;
    s += 40.267 * y;
    s += 41.274 * y;
    s += 42.281 * y;
    s += 43.288 * y;
    s += 44.295 * y;
    s += 45.302 * y;
    s += 46.309 * y;
    s += 47.316 * y;
    s += 48.323 * y;
    s += 49.330 * y;
    s += 50.337 * y;
    s += 51.344 * y;
    s += 52.351 * y;
    s += 53.358 * y;
    s += 54.365 * y;
    s += 55.372 * y;
    s += 56.379 * y;
    s += 57.386 * y;
    s += 58.393 * y;
    s += 59.400 * y;
    s += 60.407 * y;
    s += 61.414 * y;
    s += 62.421 * y;
    s += 63.428 * y;
    s += 64.435 * y;
    s += 65.442 * y;
    s += 66.449 * y;
    s += 67.456 * y;
    s += 68.463 * y;
    s += 69.470 * y;
    s += 70.477 * y;
    return fp(x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, 123.456, 7.5f) + s * 0;
}
int main() { int x = 3; double y = 1.5; S s{"", 7}; double a = f(x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, y, 1.0f); St r = g1(s, s, s, s, s, s, s, s, s, s, s, s, s, s, s, s, s, 5, 6); return (a != 10) + (k(3, 1.5) != 10) * 2 + (r.a != 14 || r.b != 5 || r.c != 6) * 4 + (full(3, 1.5) != 123.456 * 2 + 7.5 + 6) * 8; }
