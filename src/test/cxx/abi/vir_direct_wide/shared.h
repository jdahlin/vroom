/* __int128, long double, the half types and vectors passed and
   returned by functions the direct VIR builder compiles (callee.cpp), which
   also passes them on to the caller's `seen` functions */
#ifndef SHARED_H
#define SHARED_H

typedef __int128 i128;
typedef long double ld;
typedef _Float16 f16;
typedef __bf16 bf16;
typedef int v4si __attribute__((vector_size(16)));
typedef int v2si __attribute__((vector_size(8)));

struct Halves {
    f16 a, b;
};

i128 pick_i128(int which, i128 a, long b, i128 c, int d, i128 e, int f,
               i128 g, i128 h);
ld pick_ld(int which, ld a, double b, ld c, ld d, ld e, ld f, ld g, ld h, ld i,
           ld j);
f16 pick_f16(int which, f16 a, f16 b, f16 c, f16 d, f16 e, f16 f, f16 g, f16 h,
             f16 i, f16 j);
bf16 pick_bf16(int which, bf16 a, bf16 b);
void forward_all(const i128 *i, const ld *l, const f16 *h);
void store_halves(f16 *two, f16 a);
v4si add4(v4si a, v4si b, int s);
v4si less4(v4si a, v4si b);
v2si mix2(v2si a, v2si b);

void seen_i128(i128 a, int b, i128 c);
void seen_ld(ld a, int b, ld c);
void seen_f16(f16 a, f16 b);
f16 give_f16();

#endif
