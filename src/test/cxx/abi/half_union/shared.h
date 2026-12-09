/* Classes with a _Float16 or __bf16 in them, as a union with its bits or
   beside other members: SysV's eightbyte is INTEGER with an integer in it,
   else SSE. */
#ifndef SHARED_H
#define SHARED_H

struct Bits {
    union {
        __bf16 native;
        unsigned short bits;
    };
};

struct Halves {
    _Float16 a, b;
};

struct Mixed {
    _Float16 h;
    short s;
};

/* a union with a vector, over 16 bytes: in memory (std::optional<__m128i>) */
typedef long Vector __attribute__((vector_size(16)));
struct Maybe {
    union {
        char none;
        Vector value;
    };
    bool engaged;
};

struct Three {
    _Float16 v[3];
};

Bits bits_make(unsigned short v);
unsigned short bits_get(Bits b);
Halves halves_swap(Halves h);
Mixed mixed_make(float h, short s);
float mixed_sum(Mixed m);
Three three_rotate(Three t);
float three_sum(Three t);
Maybe maybe_make(long a, long b);
long maybe_get(Maybe m);

#endif
