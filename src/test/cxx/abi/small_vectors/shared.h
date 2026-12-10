/* [abi:calls] across compilers: vectors of 4 and 2 bytes, in registers and
   past the eighth on the stack */
#ifndef SHARED_H
#define SHARED_H

typedef unsigned char v4qi __attribute__((vector_size(4)));
typedef short v2hi __attribute__((vector_size(4)));
typedef signed char v2qi __attribute__((vector_size(2)));
typedef int v1si __attribute__((vector_size(4)));

v4qi twice(v4qi v);
v2hi add(v2hi a, v2hi b);
v2qi neg(v2qi v);
v1si inc(int n, v1si v);
int many(long a, long b, long c, long d, long e, long f, long g, long h,
         v2qi i, v4qi j, v2hi k);

#endif
