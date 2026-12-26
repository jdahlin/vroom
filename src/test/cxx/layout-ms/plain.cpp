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

static_assert(sizeof(Empty) == 1 && alignof(Empty) == 1);
static_assert(sizeof(Scalars) == 32 && alignof(Scalars) == 8);
static_assert(__builtin_offsetof(Scalars, c) == 0);
static_assert(__builtin_offsetof(Scalars, l) == 4);
static_assert(__builtin_offsetof(Scalars, w) == 8);
static_assert(__builtin_offsetof(Scalars, d) == 16);
static_assert(__builtin_offsetof(Scalars, p) == 24);
static_assert(sizeof(Nested) == 48 && alignof(Nested) == 8);
static_assert(__builtin_offsetof(Nested, c) == 0);
static_assert(__builtin_offsetof(Nested, s) == 8);
static_assert(__builtin_offsetof(Nested, e) == 40);
static_assert(__builtin_offsetof(Nested, tail) == 41);
static_assert(sizeof(Choice) == 16 && alignof(Choice) == 8);
static_assert(__builtin_offsetof(Choice, c) == 0);
static_assert(__builtin_offsetof(Choice, l) == 0);
static_assert(__builtin_offsetof(Choice, d) == 0);
static_assert(__builtin_offsetof(Choice, bytes) == 0);
static_assert(sizeof(Arrays) == 24 && alignof(Arrays) == 8);
static_assert(__builtin_offsetof(Arrays, c) == 0);
static_assert(__builtin_offsetof(Arrays, s) == 2);
static_assert(__builtin_offsetof(Arrays, q) == 8);
