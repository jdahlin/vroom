/* classes aligned past 8 by their own alignment-specifier or a member's,
   a class of one half, a vector of halves and a block pointer passed to
   and from functions the direct VIR builder compiles (callee.cpp) */
#ifndef SHARED_H
#define SHARED_H

typedef __bf16 v8bf __attribute__((vector_size(16)));

struct alignas(16) Own {
    long a, b;
};
struct Member {
    alignas(16) long a;
    long b;
};
struct alignas(32) Big {
    long a, b, c;
};
struct alignas(32) Doubles {
    double a, b, c, d;
};
struct Half {
    __bf16 v;
};
struct Nested {
    Half h;
};

long take_own(int k, Own x, int after);
long take_member(int k, Member x, int after);
long take_stack(long a, long b, long c, long d, long e, long f, long g,
                Own x, Member y, Big z, int after);
Big make_big(long a);
Own make_own(long a);
double take_doubles(int k, Doubles x);
Half pass_half(Half a, Nested b, int which);
v8bf pass_vector(int which, v8bf a, v8bf b);

#endif
