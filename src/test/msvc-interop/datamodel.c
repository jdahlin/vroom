/* Microsoft x64 C data model: https://learn.microsoft.com/en-us/cpp/build/x64-software-conventions */
#if defined(_MSC_VER) && !defined(__clang__)
#include <stddef.h>
#define OFFSET(T, M) offsetof(T, M)
#else
#define OFFSET(T, M) __builtin_offsetof(T, M)
#endif
#if !defined(_MSC_VER) || _MSC_VER != 1952
#error expected Microsoft compatibility version 19.52
#endif
#if defined(__clang__) && (__LDBL_MANT_DIG__ != 53 || __SIZEOF_LONG_DOUBLE__ != 8)
#error incorrect Microsoft long-double predefines
#endif
_Static_assert(sizeof(char) == 1 && sizeof(short) == 2 && sizeof(int) == 4, "integer widths");
_Static_assert(sizeof(long) == 4 && sizeof(long long) == 8, "LLP64");
_Static_assert(sizeof(void *) == 8 && _Alignof(void *) == 8, "pointer width");
_Static_assert(sizeof(long double) == 8 && _Alignof(long double) == 8, "binary64 long double");
struct Scalar { char c; long l; unsigned short w; long double d; void *p; };
_Static_assert(sizeof(struct Scalar) == 32 && _Alignof(struct Scalar) == 8, "record size");
_Static_assert(OFFSET(struct Scalar, l) == 4 && OFFSET(struct Scalar, w) == 8, "field offsets");
_Static_assert(OFFSET(struct Scalar, d) == 16 && OFFSET(struct Scalar, p) == 16 + 8, "field offsets");

struct Bits { unsigned char a : 4; unsigned int b : 4; char c; };
struct ZeroBits { unsigned int a : 5; unsigned int : 0; char c; };
_Static_assert(sizeof(struct Bits) == 12 && OFFSET(struct Bits, c) == 8, "MS bitfields");
_Static_assert(sizeof(struct ZeroBits) == 8 && OFFSET(struct ZeroBits, c) == 4, "zero-width bitfield");
#if defined(__clang__)
_Static_assert(sizeof(__builtin_va_list) == 8, "Windows va_list");
_Static_assert(__builtin_bit_cast(unsigned long long, 1.0L) == 0x3ff0000000000000ULL, "long double bits");
_Static_assert(__builtin_bit_cast(unsigned long long,
    __builtin_bit_cast(long double, 0x3ff0000000000000ULL)) == 0x3ff0000000000000ULL, "long double round trip");
_Static_assert(__builtin_types_compatible_p(__typeof__(sizeof(0)), unsigned long long), "size_t");
_Static_assert(__builtin_types_compatible_p(__typeof__((int *)0 - (int *)0), long long), "ptrdiff_t");
#endif
