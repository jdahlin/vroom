//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
//% skip when=os:darwin why=libc++abi has no type_info of _Float16
// std: c++20
/* cxx-run-flags: -fexceptions */
/* cxx-run-requires: os!=windows */
/* [ext:clang_float16] _Float16 and __bf16: conversions, arithmetic with
   clang's excess precision, comparisons, static data, calls, structs,
   varargs, templates and exceptions, the bytes printed */
#include <stdio.h>
#include <stdarg.h>
typedef _Float16 H; typedef __bf16 B;
static unsigned bits(H h) { return __builtin_bit_cast(unsigned short, h); }
static unsigned bits(B h) { return __builtin_bit_cast(unsigned short, h); }
__attribute__((noinline)) H rh(float x) { return (H)x; }
__attribute__((noinline)) B rb(float x) { return (B)x; }
volatile float vf = 1.0f + 1.0f/1024.0f;
H gh = 1.5f16; B gb = 2.25f; H garr[3] = {1.0f16, 2.0f16, 1.0f16/3.0f16};
struct S2 { H a, b; }; struct S3 { H a, b, c; }; struct SM { H a; float f; }; struct SU { H a; short s; }; struct SB { B a; H b; }; struct S5 { H a[5]; }; struct S1 { H v; }; struct SI { H a; int i; }; struct SD { H a; double d; }; struct SF { float f; H h; };
__attribute__((noinline)) S2 f2(S2 s) { return {s.b, s.a}; }
__attribute__((noinline)) S3 f3(S3 s) { return {s.c, s.a, s.b}; }
__attribute__((noinline)) SM fm(SM s) { return {s.a * 2, s.f + 1}; }
__attribute__((noinline)) SU fu(SU s) { return {(H)(s.a + 1), (short)(s.s + 1)}; }
__attribute__((noinline)) SB fb(SB s) { return {s.a, s.b}; }
__attribute__((noinline)) S5 f5(S5 s) { s.a[4] = s.a[0] + s.a[3]; return s; }
__attribute__((noinline)) S1 f1(S1 s) { return {(H)(s.v + 1)}; }
__attribute__((noinline)) SI fi(SI s) { return {(H)(s.a + 1), s.i + 1}; }
__attribute__((noinline)) SD fd(SD s) { return {(H)(s.a + 1), s.d + 1}; }
__attribute__((noinline)) SF ff(SF s) { return {s.f + 1, (H)(s.h + 1)}; }
__attribute__((noinline)) H many(H a, B b, H c, H d, H e, H f, H g, H h, H i, H j, float k, B l) { return a + c + d + e + f + g + h + i + j + (H)k + (H)(float)b + (H)(float)l; }
__attribute__((noinline)) void vh(int n, ...) { va_list ap; va_start(ap, n); for (int i = 0; i < n; i++) { H h = va_arg(ap, H); B b = va_arg(ap, B); printf("va %04x %04x\n", bits(h), bits(b)); } va_end(ap); }
template<H V> struct T { static H get() { return V; } };
int main() {
    H a = (H)vf, b = a / 1024, c = b;
    H r1 = a + b + c; H r2 = a + b; r2 += c; H r3 = a * a * a; H r4 = -(a + b) + c;
    printf("x %04x %04x %04x %04x %04x %04x\n", bits(a), bits(b), bits(r1), bits(r2), bits(r3), bits(r4));
    B ba = (B)vf, bb = ba / 256, bc = bb; B q1 = ba + bb + bc; B q2 = ba; q2 += bb * bb; B q3 = ba * ba * ba;
    printf("bf %04x %04x %04x %04x %04x\n", bits(ba), bits(bb), bits(q1), bits(q2), bits(q3));
    printf("mix %f %f %f\n", (double)(float)(a + b), (double)(a + 1.0f), (double)(a + 1.0));
    constexpr H ka = 1.0f16 + 1.0f16/1024, kb = ka/1024; constexpr H k1 = ka + kb + kb; static_assert(k1 == ka + kb + kb); printf("k %04x %04x\n", bits(k1), bits((H)(ka + kb + kb)));
    printf("conv %04x %04x %04x %04x %04x %04x %04x\n", bits((H)3), bits((H)70000), bits((H)-5L), bits((H)123456u), bits((H)true), bits((H)(__int128)1000), bits((H)0.1L));
    printf("bfc %04x %04x %04x %04x %04x %04x\n", bits((B)0x1010001), bits((B)70000u), bits((B)-5L), bits((B)0.1), bits((B)0.1L), bits((B)(__int128)123456789));
    printf("d %04x %04x %04x\n", bits((H)1.00048828125), bits((H)(1.0 + 1.0/2048 + 1.0/(1<<30))), bits((H)1e10));
    printf("to %d %ld %u %f %f %Lf %d\n", (int)gh, (long)(H)-3.7f, (unsigned)gb, (double)gb, (double)(float)gh, (long double)gh, (int)(__int128)(H)100);
    long double ld = gb; printf("q %Lf\n", ld);
    volatile H vh1 = 2; vh1 = vh1 + 1; vh1 += 2; vh1++; --vh1; printf("vol %04x\n", bits((H)vh1));
    H inf = __builtin_inff(); H nan = __builtin_nanf("0x123000"); printf("nan %04x %d %d %d %d %d %d\n", bits(nan), nan == nan, nan != nan, nan < inf, inf > 1, !nan, bool(a));
    H nz = -0.0f16; printf("z %d %d %04x %d\n", nz == 0, !nz, bits(-nz), bits(a) == bits(a));
    H s = a; H p = s++; H q = ++s; printf("inc %04x %04x %04x\n", bits(p), bits(q), bits(s));
    printf("g %04x %04x %04x %04x %04x\n", bits(gh), bits(gb), bits(garr[2]), bits(rh(3.14159f)), bits(rb(3.14159f)));
    S2 s2 = f2({1, 2}); S3 s3 = f3({1, 2, 3}); SM sm = fm({3, 4}); SU su = fu({5, 6}); SB sb = fb({(B)1, (H)2}); S5 s5 = f5({{1, 2, 3, 4, 5}}); S1 s1 = f1({7}); SI si = fi({8, 9}); SD sd = fd({1, 2}); SF sf = ff({1, 2});
    printf("s %f %f %f %f %f %f %f %d %d %f %f %f %f %d %f %f %f\n", (double)s2.a, (double)s2.b, (double)s3.a, (double)s3.c, (double)sm.a, (double)sm.f, (double)su.a, su.s, bits(sb.a), (double)sb.b, (double)s5.a[4], (double)s1.v, (double)si.a, si.i, sd.d, (double)sf.h, sf.f);
    printf("many %f\n", (double)many(1,2,3,4,5,6,7,8,9,10,11,12));
    vh(2, (H)1, (B)2, (H)3, (B)4);
    printf("t %04x\n", bits(T<1.25f16>::get()));
    H arr[4] = {1, 2}; for (H &x : arr) x += 0.5f16; printf("arr %f %f %f\n", (double)arr[0], (double)arr[1], (double)arr[3]);
    printf("cmp %d %d %d %d\n", a < b, a + b > a, ba < a, ba == bb);
    H cond = a > b ? a : (H)(float)ba; auto mixed = a > b ? ba : a; printf("c %04x %04x %d\n", bits(cond), bits(mixed), (int)sizeof(mixed));
    H e1 = (a, a + b); printf("e %04x %04x\n", bits(e1), bits(a + b));
    try { throw r1; } catch (H h) { printf("catch %04x\n", bits(h)); }
    try { throw (B)3; } catch (H) { printf("wrong\n"); } catch (B h) { printf("catch %04x\n", bits(h)); }
}
