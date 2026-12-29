/* arm64: a relaxed load is ldr and a relaxed store str; an acquire or a
 * sequentially consistent load is ldar, a release or a sequentially consistent
 * store stlr.
 *
 * (the patterns are their encodings: ldr, ldar, str and stlr of w0 or w1)
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: _Z12load_relaxedPi: \t\.inst\t0xb9400000
 * MATCH: _Z12load_acquirePi: \t\.inst\t0x88dffc00
 * MATCH: _Z13store_relaxedPii: \t\.inst\t0xb9000001
 * MATCH: _Z13store_releasePii: \t\.inst\t0x889ffc01
 * COUNT: _Z7wrapperPii: 0x889ffc|b\.|cb: 0
 */
int load_relaxed(int *p)
{
    return __atomic_load_n(p, __ATOMIC_RELAXED);
}
int load_acquire(int *p)
{
    return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}
void store_relaxed(int *p, int v)
{
    __atomic_store_n(p, v, __ATOMIC_RELAXED);
}
void store_release(int *p, int v)
{
    __atomic_store_n(p, v, __ATOMIC_RELEASE);
}
inline void store(int *p, int v, int order)
{
    __atomic_store_n(p, v, order);
}
void wrapper(int *p, int v)
{
    store(p, v, __ATOMIC_RELAXED);
}
