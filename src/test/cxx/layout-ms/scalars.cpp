/* [msvc.layout.scalar] Sizes and member offsets from the Microsoft x64 ABI. */
#if defined(_MSC_VER) && !defined(__clang__)
#include <stddef.h>
#define OFFSET(T, M) offsetof(T, M)
#else
#define OFFSET(T, M) __builtin_offsetof(T, M)
#endif
struct AllScalars {
    bool b; char c; signed char sc; unsigned char uc; char8_t c8;
    short s; unsigned short us; char16_t c16; wchar_t w;
    int i; unsigned u; long l; unsigned long ul; char32_t c32; float f;
    long long ll; unsigned long long ull; double d; long double ld;
    decltype(nullptr) np; void *p;
};
struct ScalarArrays { char c; AllScalars a[2]; short b[2][3]; };
struct References { char c; int &r; int &&rr; void (*f)(); };
#if defined(_MSC_VER)
static_assert(sizeof(AllScalars) == 88 && alignof(AllScalars) == 8);
static_assert(OFFSET(AllScalars, b) == 0 && OFFSET(AllScalars, c) == 1);
static_assert(OFFSET(AllScalars, sc) == 2 && OFFSET(AllScalars, uc) == 3);
static_assert(OFFSET(AllScalars, c8) == 4 && OFFSET(AllScalars, s) == 6);
static_assert(OFFSET(AllScalars, us) == 8 && OFFSET(AllScalars, c16) == 10);
static_assert(OFFSET(AllScalars, w) == 12 && OFFSET(AllScalars, i) == 16);
static_assert(OFFSET(AllScalars, u) == 20 && OFFSET(AllScalars, l) == 24);
static_assert(OFFSET(AllScalars, ul) == 28 && OFFSET(AllScalars, c32) == 32);
static_assert(OFFSET(AllScalars, f) == 36 && OFFSET(AllScalars, ll) == 40);
static_assert(OFFSET(AllScalars, ull) == 48 && OFFSET(AllScalars, d) == 56);
static_assert(OFFSET(AllScalars, ld) == 64 && OFFSET(AllScalars, np) == 72);
static_assert(OFFSET(AllScalars, p) == 80);
static_assert(sizeof(ScalarArrays) == 200 && alignof(ScalarArrays) == 8);
static_assert(OFFSET(ScalarArrays, a) == 8 && OFFSET(ScalarArrays, b) == 184);
static_assert(sizeof(References) == 32 && alignof(References) == 8);
/* MSVC offsetof dereferences a reference member, so the oracle for these
   offsets is cl /d1reportSingleClassLayoutReferences. */
#if defined(__clang__)
static_assert(OFFSET(References, r) == 8 && OFFSET(References, rr) == 16);
#endif
static_assert(OFFSET(References, f) == 24);
#endif
// LAYOUT: record AllScalars 88 8
// LAYOUT: field AllScalars b 0
// LAYOUT: field AllScalars c 1
// LAYOUT: field AllScalars sc 2
// LAYOUT: field AllScalars uc 3
// LAYOUT: field AllScalars c8 4
// LAYOUT: field AllScalars s 6
// LAYOUT: field AllScalars us 8
// LAYOUT: field AllScalars c16 10
// LAYOUT: field AllScalars w 12
// LAYOUT: field AllScalars i 16
// LAYOUT: field AllScalars u 20
// LAYOUT: field AllScalars l 24
// LAYOUT: field AllScalars ul 28
// LAYOUT: field AllScalars c32 32
// LAYOUT: field AllScalars f 36
// LAYOUT: field AllScalars ll 40
// LAYOUT: field AllScalars ull 48
// LAYOUT: field AllScalars d 56
// LAYOUT: field AllScalars ld 64
// LAYOUT: field AllScalars np 72
// LAYOUT: field AllScalars p 80
// LAYOUT: record ScalarArrays 200 8
// LAYOUT: field ScalarArrays c 0
// LAYOUT: field ScalarArrays a 8
// LAYOUT: field ScalarArrays b 184
// LAYOUT: record References 32 8
// LAYOUT: field References c 0
// LAYOUT: field References r 8
// LAYOUT: field References rr 16
// LAYOUT: field References f 24
