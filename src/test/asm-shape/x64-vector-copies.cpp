/* A cast between vector types and the low lane of a vector are no values of their own to the
 * register allocator (x64_vir_copies_bypass).
 *
 * Why: the cast is no instruction, but where it and its source both lived on it had a second
 * register and a movaps, and Skia's stages, which see the same lanes as floats and as integers,
 * spilled for it (SkOpts.cpp: 300 copies and 220 stack accesses fewer).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 *
 * change: one vector read as floats and as integers, by operations that write a third register or
 * memory; the low lane read by a scalar operation while the vector lives on
 * NO-TEXT: both: movaps\t%xmm[1-9], %xmm
 * NO-TEXT: low: movaps\t%xmm[1-9], %xmm
 * NO-TEXT: written: movaps
 * NO-TEXT: high: movaps
 *
 * keep, never: a store writes the lane and a compare reads it, not the vector
 * TEXT: stored: movss\t%xmm\d+, \(%rdi\)
 * TEXT: stored: movss\t%xmm\d+, 4\(%rdi\)
 * TEXT: compared: ucomiss
 * keep, never: another lane is a shuffle
 * TEXT: high: pshufd
 */
typedef float F __attribute__((vector_size(16)));
typedef int I __attribute__((vector_size(16)));
extern "C" void both(F v, F *p, I *q)
{
    I bits = (I)v;
    q[0] = bits;
    p[0] = p[0] + v;
    q[1] = q[1] + bits;
    p[1] = p[1] * v;
    q[2] = q[2] ^ bits;
}
extern "C" void low(F v, float *x, F *p)
{
    x[0] = x[0] * v[0];
    p[0] = p[0] + v;
    x[1] = x[1] + v[0];
    p[1] = p[1] * v;
}
extern "C" void stored(F v, float *x, I *q)
{
    x[0] = v[0];
    q[0] = (I)v;
    x[1] = v[0];
}
extern "C" int compared(F v, F w, F *p)
{
    p[0] = v;
    return v[0] < w[0];
}
extern "C" F written(F v, F w)
{
    return (F)((I)v + (I)w) * v;
}
extern "C" float high(F v)
{
    return v[1] + v[0];
}
