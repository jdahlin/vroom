/* SysV 3.2.3: a class of one 32-byte vector without AVX is in memory, as is a union of two
 * 16-byte vectors; a union of 8-byte vectors twice is two SSE registers.
 *
 * Why: a class of a _Float16 or __int128 vector over 16 bytes was read from a register,
 * and a union whose vectors repeat offsets was taken for one that is not homogeneous:
 * clang's callers pass them elsewhere.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: halves: movups\s+(16)?\(%rax\)
 * MATCH: quads: movups\s+(16)?\(%rax\)
 * MATCH: big: movups\s+(16)?\(%rax\)
 * NO-MATCH: pairs: \(%r
 */
typedef int Pair __attribute__((vector_size(8)));
typedef float Reals __attribute__((vector_size(8)));
typedef int Words __attribute__((vector_size(16)));
struct Halves {
    _Float16 v __attribute__((vector_size(32)));
};
struct Quads {
    __int128 v __attribute__((vector_size(32)));
};
union Big {
    Words w[2];
};
union Pairs {
    Pair p[2];
    Reals r[2];
};
extern "C" {
Halves halves(Halves x) { return x; }
Quads quads(Quads x) { return x; }
Big big(Big x) { return x; }
Pairs pairs(Pairs x) { return x; }
}
