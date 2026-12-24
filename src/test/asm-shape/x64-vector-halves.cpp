/* Two vectors kept in one class are joined and split in registers.
 *
 * Why: Skia's raster pipeline passes a zmm of floats as two ymm, held in a struct that a memcpy
 * turns into the zmm and back.  The struct stayed in memory: a load of 64 bytes that waits for
 * the two stores of 32 before it, in each stage of a gradient (4 to 5 times clang's cycles).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -mavx512f -mavx512bw -mavx512vl -mavx512dq
 * NO-MATCH: _Z5stageDv8_fS_PKf: rsp
 * MATCH: _Z5stageDv8_fS_PKf: vinserti64x4
 * MATCH: _Z5stageDv8_fS_PKf: vextracti64x4
 * NO-MATCH: _Z6narrowDv4_fS_PKf: rsp
 * MATCH: _Z6narrowDv4_fS_PKf: vinsertf128
 * MATCH: _Z6narrowDv4_fS_PKf: vextractf128
 * MATCH: _Z7escapesDv8_fS_: rsp
 */
typedef float F16 __attribute__((vector_size(64)));
typedef float F8 __attribute__((vector_size(32)));
typedef float F4 __attribute__((vector_size(16)));
template <class V> struct Halves {
    V low, high;
};
template <class W, class V> static inline W join(V a, V b)
{
    Halves<V> h{a, b};
    W w;
    __builtin_memcpy(&w, &h, sizeof w);
    return w;
}
template <class W, class V> static inline void split(W w, V *a, V *b)
{
    Halves<V> h;
    __builtin_memcpy(&h, &w, sizeof w);
    *a = h.low;
    *b = h.high;
}
extern void next(F8, F8);
extern void next(F4, F4);
extern void look(const Halves<F8> *);
void stage(F8 a, F8 b, const float *m)
{
    split(join<F16>(a, b) * m[0] + m[1], &a, &b);
    next(a, b);
}
void narrow(F4 a, F4 b, const float *m)
{
    split(join<F8>(a, b) * m[0] + m[1], &a, &b);
    next(a, b);
}
/* (an object whose address is given away is in memory) */
void escapes(F8 a, F8 b)
{
    Halves<F8> h{a, b};
    look(&h);
}
