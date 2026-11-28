/* [ext:gnu_attributes], [dcl.typedef]/3: a typedef-name redeclaring a
   class's or enumeration's own name with aligned: the name has the
   alignment, an elaborated-type-specifier ([dcl.type.elab]) the type's */
#include <stddef.h>

typedef struct S1 {
    char c;
} S1 __attribute__((aligned(8)));
static_assert(alignof(S1) == 8 && alignof(struct S1) == 1 && sizeof(S1) == 1);

typedef struct __attribute__((aligned(4))) S3 {
    char c;
} S3 __attribute__((aligned(16)));
static_assert(alignof(S3) == 16 && alignof(struct S3) == 4);

struct S4 {
    char c[16];
};
typedef struct S4 S4 __attribute__((aligned(16)));
typedef S4 S4; /* keeps it */
static_assert(alignof(S4) == 16 && alignof(struct S4) == 1);

typedef enum E { e0 } E __attribute__((aligned(8)));
static_assert(alignof(E) == 8 && alignof(enum E) == 4);

struct M {
    char a;
    S1 s;
    char b;
    struct S1 t;
    char d;
    S4 u;
};
static_assert(offsetof(M, s) == 8 && offsetof(M, t) == 10);
static_assert(offsetof(M, u) == 16 && alignof(M) == 16);

S4 g;

int main()
{
    typedef struct L {
        char c;
    } L __attribute__((aligned(32)));
    static_assert(alignof(L) == 32 && alignof(struct L) == 1);
    L l;
    S4 a;
    if (reinterpret_cast<unsigned long>(&g) % 16 ||
        reinterpret_cast<unsigned long>(&a) % 16 ||
        reinterpret_cast<unsigned long>(&l) % 32)
        return 1;
    return 0;
}
