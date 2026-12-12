/* Microsoft x64 ABI: scalar widths, padding, nesting, and unions.
 * [msvc.layout.scalar] [msvc.layout.aggregate] [msvc.layout.union]
 * Microsoft x64 ABI conventions: https://learn.microsoft.com/en-us/cpp/build/x64-software-conventions
 * These assertions are compiled by cl and Clang's MSVC target. */
#if defined(_MSC_VER) && !defined(__clang__)
#include <stddef.h>
#define OFFSET(T, M) offsetof(T, M)
#else
#define OFFSET(T, M) __builtin_offsetof(T, M)
#endif

struct Empty {};
struct Scalars {
    char c;
    long l;
    wchar_t w;
    long double d;
    void *p;
};
struct Nested { char c; Scalars s; Empty e; char tail; };
union Choice { char c; long l; double d; char bytes[13]; };
struct Arrays { char c; short s[3]; long long q[2]; };

#if defined(_MSC_VER)
static_assert(sizeof(long) == 4 && sizeof(wchar_t) == 2);
static_assert(sizeof(long double) == 8 && sizeof(void *) == 8);
static_assert(sizeof(Empty) == 1 && alignof(Empty) == 1);
static_assert(sizeof(Scalars) == 32 && alignof(Scalars) == 8);
static_assert(OFFSET(Scalars, l) == 4 && OFFSET(Scalars, w) == 8);
static_assert(OFFSET(Scalars, d) == 16 && OFFSET(Scalars, p) == 24);
static_assert(sizeof(Nested) == 48 && alignof(Nested) == 8);
static_assert(OFFSET(Nested, s) == 8 && OFFSET(Nested, e) == 40);
static_assert(OFFSET(Nested, tail) == 41);
static_assert(sizeof(Choice) == 16 && alignof(Choice) == 8);
static_assert(OFFSET(Choice, bytes) == 0);
static_assert(sizeof(Arrays) == 24 && alignof(Arrays) == 8);
static_assert(OFFSET(Arrays, s) == 2 && OFFSET(Arrays, q) == 8);

#endif

// LAYOUT: record Empty 1 1
// LAYOUT: record Scalars 32 8
// LAYOUT: field Scalars c 0
// LAYOUT: field Scalars l 4
// LAYOUT: field Scalars w 8
// LAYOUT: field Scalars d 16
// LAYOUT: field Scalars p 24
// LAYOUT: record Nested 48 8
// LAYOUT: field Nested c 0
// LAYOUT: field Nested s 8
// LAYOUT: field Nested e 40
// LAYOUT: field Nested tail 41
// LAYOUT: record Choice 16 8
// LAYOUT: field Choice c 0
// LAYOUT: field Choice l 0
// LAYOUT: field Choice d 0
// LAYOUT: field Choice bytes 0
// LAYOUT: record Arrays 24 8
// LAYOUT: field Arrays c 0
// LAYOUT: field Arrays s 2
// LAYOUT: field Arrays q 8
