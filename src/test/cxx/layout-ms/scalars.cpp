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
#endif
static_assert(OFFSET(References, f) == 24);
#endif
static_assert(sizeof(AllScalars) == 88 && alignof(AllScalars) == 8);
static_assert(__builtin_offsetof(AllScalars, b) == 0);
static_assert(__builtin_offsetof(AllScalars, c) == 1);
static_assert(__builtin_offsetof(AllScalars, sc) == 2);
static_assert(__builtin_offsetof(AllScalars, uc) == 3);
static_assert(__builtin_offsetof(AllScalars, c8) == 4);
static_assert(__builtin_offsetof(AllScalars, s) == 6);
static_assert(__builtin_offsetof(AllScalars, us) == 8);
static_assert(__builtin_offsetof(AllScalars, c16) == 10);
static_assert(__builtin_offsetof(AllScalars, w) == 12);
static_assert(__builtin_offsetof(AllScalars, i) == 16);
static_assert(__builtin_offsetof(AllScalars, u) == 20);
static_assert(__builtin_offsetof(AllScalars, l) == 24);
static_assert(__builtin_offsetof(AllScalars, ul) == 28);
static_assert(__builtin_offsetof(AllScalars, c32) == 32);
static_assert(__builtin_offsetof(AllScalars, f) == 36);
static_assert(__builtin_offsetof(AllScalars, ll) == 40);
static_assert(__builtin_offsetof(AllScalars, ull) == 48);
static_assert(__builtin_offsetof(AllScalars, d) == 56);
static_assert(__builtin_offsetof(AllScalars, ld) == 64);
static_assert(__builtin_offsetof(AllScalars, np) == 72);
static_assert(__builtin_offsetof(AllScalars, p) == 80);
static_assert(sizeof(ScalarArrays) == 200 && alignof(ScalarArrays) == 8);
static_assert(__builtin_offsetof(ScalarArrays, c) == 0);
static_assert(__builtin_offsetof(ScalarArrays, a) == 8);
static_assert(__builtin_offsetof(ScalarArrays, b) == 184);
static_assert(sizeof(References) == 32 && alignof(References) == 8);
static_assert(__builtin_offsetof(References, c) == 0);
static_assert(__builtin_offsetof(References, f) == 24);
