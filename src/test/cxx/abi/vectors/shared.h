/* [abi:calls] vectors and classes of vectors across compilers */
#ifndef SHARED_H
#define SHARED_H

typedef int I4 __attribute__((__vector_size__(16)));
typedef float F4 __attribute__((__vector_size__(16)));
typedef int I2 __attribute__((__vector_size__(8)));

struct One {
    I4 v;
};
struct Two {
    I4 a;
    F4 b;
};
struct Four {
    I4 a, b, c, d;
};
struct Short {
    I2 a, b;
};
struct Five {
    I4 a, b, c, d, e;
};

I4 vadd(I4 a, I4 b);
I2 vpair(int x, I2 a, double d, I2 b);
int vmany(I4 a, I4 b, I4 c, I4 d, I4 e, I4 f, I4 g, I4 h, int x, I4 i, I2 j);
One one(One a, int x);
Two two(Two a, Two b);
Four four(int x, Four a, Four b, Four c);
Short shorts(Short a, Short b);
Five five(Five a);

#endif
