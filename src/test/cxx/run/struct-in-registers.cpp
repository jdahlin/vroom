/* Structs of small members returned and passed in registers, with padding between and behind the
   members, negative values, members written twice, and unions over them. */
extern "C" int printf(const char *, ...);
#define N [[gnu::noinline]]
struct R { const int *p; int e; bool f; };
struct M { short a; signed char b; int c; };
struct B8 { signed char v[8]; };
struct F { float x; bool on; };
struct S3 { signed char a, b, c; };
struct T { long long l; int i; signed char c; short s; };
struct W { int a : 5; int b : 11; signed char c; short d; };
N R next(const int *p, int e, bool f) { return {p + e, e, f}; }
N M mixed(int a, int b, int c) { return {(short)a, (signed char)b, c}; }
N B8 bytes(int x) { B8 r; r.v[0] = x; r.v[1] = x >> 1; r.v[2] = -x; r.v[3] = 7; r.v[4] = x * 3; r.v[5] = -1; r.v[6] = x ^ 85; r.v[7] = x + 100; return r; }
N F flagged(float x, bool on) { return {x * 2, on}; }
N S3 three(int a) { return {(signed char)a, (signed char)(a + 1), (signed char)(a * 5)}; }
N T tail(long long l, int i) { return {l, i, (signed char)i, (short)(i * 3)}; }
N W bits(int a, int b) { W w{}; w.a = a; w.b = b; w.c = (signed char)(a - b); w.d = (short)(a * b); return w; }
N M twice(int a) { M m{1, 2, 3}; m.b = (signed char)a; m.a = (short)a; m.b = (signed char)(m.b + m.a); return m; }
N unsigned overlay(int a, int b) { union { unsigned u; unsigned char c[4]; unsigned short s[2]; } u; u.u = a; u.c[1] = (unsigned char)b; u.s[1] = (unsigned short)(b * 3); return u.u; }
N unsigned long long joined(short a, signed char b, signed char c, int d) { struct { short a; signed char b, c; int d; } s{a, b, c, d}; unsigned long long r; __builtin_memcpy(&r, &s, 8); return r; }
N long long take(R r, M m, F f, S3 s) { return *r.p + r.e * 2 + r.f + m.a * 3 + m.b * 5 + m.c + (long long)f.x + f.on + s.a + s.b * 7 + s.c; }
int main()
{
    int a[40];
    for (int i = 0; i < 40; i++) a[i] = i * 1001 - 9;
    const int values[] = {0, 1, -1, 5, 127, 128, -128, 255, 32767, -32769, 65535, 1 << 30, -2147483647};
    for (int v : values) {
        const R r = next(a, v & 31, v & 1); const M m = mixed(v, v >> 3, -v); const B8 b = bytes(v & 0xffff);
        const F f = flagged((float)(v % 1000), v < 0); const S3 s = three(v & 0xfff); const T t = tail(v * 3ll, v & 0xffff);
        const W w = bits(v & 15, v & 1023); const M z = twice(v & 0x7fff);
        printf("%d %d %d|%d %d %d|", *r.p, r.e, r.f, m.a, m.b, m.c);
        for (signed char c : b.v) printf("%d ", c);
        printf("|%g %d|%d %d %d|%lld %d %d %d|%d %d %d %d|%d %d %d|%x %llx %lld\n", f.x, f.on, s.a, s.b, s.c, t.l, t.i, t.c, t.s, w.a, w.b, w.c, w.d, z.a, z.b, z.c,
               overlay(v, v & 0xfff), joined((short)v, (signed char)(v >> 2), (signed char)~v, v), take(r, m, f, s));
    }
}
