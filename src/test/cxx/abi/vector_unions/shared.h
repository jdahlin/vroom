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
    __int128 one __attribute__((vector_size(16)));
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
/* a vector beside a scalar */
struct Beside {
    Pair p;
    long long n;
};
struct Behind {
    double d;
    Shorts s;
};

/* (the scalars around them show that no other register is taken) */
Vectors vectors(int a, Vectors x, double d, Vectors y);
Integers integers(int a, Integers x, double d, Integers y);
Reals reals(int a, Reals x, double d, Reals y);
Low low(int a, Low x, double d, Low y);
Halves halves(int a, Halves x, double d, Halves y);
Lone lone(int a, Lone x, double d, Lone y);
Beside beside(int a, Beside x, double d, Beside y);
Behind behind(int a, Behind x, double d, Behind y);

#endif
