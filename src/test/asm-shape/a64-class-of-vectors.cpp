/* AAPCS64 B.5, C.2: a union of vectors at repeating offsets is a homogeneous short-vector
 * aggregate, one vector register a member; a class of a 32-byte vector is by reference.
 *
 * Why: such a union went in general registers or by reference: clang's callers pass it in
 * vector registers.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-sema2
 * NO-MATCH: pairs: \t(ldr|str|ldp|stp|fmov|mov)
 * NO-MATCH: big: \t(ldr|str|ldp|stp|fmov|mov)
 * NO-MATCH: nested: \t(ldr|str|ldp|stp|fmov|mov)
 * MATCH: wide: \[x8
 */
typedef int Pair __attribute__((vector_size(8)));
typedef float Reals __attribute__((vector_size(8)));
typedef int Words __attribute__((vector_size(16)));
typedef float Floats __attribute__((vector_size(16)));
union Pairs {
    Pair p[2];
    Reals r[2];
};
union Big {
    Words w[2];
    Floats f[2];
};
struct Nested {
    union {
        Pair p;
        Reals r;
    } u;
    Pair q;
};
struct Wide {
    int v __attribute__((vector_size(32)));
};
extern "C" {
Pairs pairs(Pairs x) { return x; }
Big big(Big x) { return x; }
Nested nested(Nested x) { return x; }
Wide wide(Wide x) { return x; }
}
