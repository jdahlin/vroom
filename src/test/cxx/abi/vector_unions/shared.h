/* Classes of at most 16 bytes with a vector in them (SIMDe's private unions):
   SysV merges each eightbyte's classes, AAPCS64 passes a union of vectors of
   one size as the vector. */
#ifndef SHARED_H
#define SHARED_H

typedef unsigned Words __attribute__((vector_size(16)));
typedef long long Longs __attribute__((vector_size(16)));
typedef float Floats __attribute__((vector_size(16)));
typedef int Pair __attribute__((vector_size(8)));
typedef short Shorts __attribute__((vector_size(8)));
typedef long long One __attribute__((vector_size(8)));

/* one vector register (vectors of __int128 and _Float16 among them) */
union Vectors {
    Words w;
    Longs l;
    Floats f;
#ifdef __x86_64__
    __int128 one __attribute__((vector_size(16)));
#endif
    _Float16 eight __attribute__((vector_size(16)));
};
/* two general registers */
union Integers {
    Words w;
    unsigned long long u[2];
};
/* SysV: two SSE registers */
union Reals {
    Words w;
    float f[4];
};
/* SysV: an INTEGER and an SSE eightbyte */
union Low {
    Floats f;
    long long first;
};
/* one of 8 bytes */
union Halves {
    Pair p;
    Shorts s;
};
/* ... __m64 among them: SSE on Linux */
union Lone {
    Pair p;
    One o;
};
/* clang's and GCC's <1 x double> is of SysV's class MEMORY, and so is a class
   with one */
typedef double OneDouble __attribute__((vector_size(8)));
struct Double {
    OneDouble d;
};
union DoubleOrWord {
    OneDouble d;
    long long n;
};
/* a vector beside a scalar */
struct Beside {
    Pair p;
    long long n;
};
struct Behind {
    double d;
    Shorts s;
};

/* AAPCS64: homogeneous, in two vector registers; SysV: two SSE registers, or
   in memory (over 16 bytes) */
typedef float Reals2 __attribute__((vector_size(8)));
union PairsOfTwo {
    Pair p[2];
    Reals2 r[2];
};
struct UnionAndPair {
    union {
        Pair p;
        Reals2 r;
    } u;
    Pair q;
};
union Big {
    Words w[2];
    Floats f[2];
};
/* a vector not at its alignment, and one in a class of more alignment */
struct __attribute__((packed)) Packed {
    char c;
    Pair p;
};
struct alignas(16) Aligned {
    Pair p;
};
/* 32 bytes in one vector: by reference, in memory without AVX */
struct Wide {
    int v __attribute__((vector_size(32)));
};
struct WideHalves {
    _Float16 v __attribute__((vector_size(32)));
};

/* (the scalars around them show that no other register is taken) */
Vectors vectors(int a, Vectors x, double d, Vectors y);
Integers integers(int a, Integers x, double d, Integers y);
Reals reals(int a, Reals x, double d, Reals y);
Low low(int a, Low x, double d, Low y);
Halves halves(int a, Halves x, double d, Halves y);
Lone lone(int a, Lone x, double d, Lone y);
Double one_double(int a, Double x, double d, Double y);
DoubleOrWord double_or_word(int a, DoubleOrWord x, double d, DoubleOrWord y);
Beside beside(int a, Beside x, double d, Beside y);
Behind behind(int a, Behind x, double d, Behind y);
PairsOfTwo pairs_of_two(int a, PairsOfTwo x, double d, PairsOfTwo y);
UnionAndPair union_and_pair(int a, UnionAndPair x, double d, UnionAndPair y);
Big big(int a, Big x, double d, Big y);
Packed packed(int a, Packed x, double d, Packed y);
Aligned aligned(int a, Aligned x, double d, Aligned y);
Wide wide(int a, Wide x, double d, Wide y);
WideHalves wide_halves(int a, WideHalves x, double d, WideHalves y);
int unnamed(int count, ...);

#endif
