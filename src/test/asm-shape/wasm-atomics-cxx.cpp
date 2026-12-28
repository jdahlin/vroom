/* and, or and xor of an object other threads use are one instruction each.
 *
 * TARGET: wasm32-unknown-emscripten
 * FLAGS: -matomics
 * LEVEL: -O2
 * TEXT: both: i32\.atomic\.rmw\.and
 * TEXT: either: i32\.atomic\.rmw8\.or_u
 * TEXT: one: i64\.atomic\.rmw\.xor
 * NO-TEXT: both: cmpxchg
 * NO-TEXT: either: cmpxchg
 * NO-TEXT: one: cmpxchg
 */
extern "C" int both(int *p, int v)
{
    return __atomic_fetch_and(p, v, 5);
}
extern "C" unsigned char either(unsigned char *p, int v)
{
    return __sync_fetch_and_or(p, v);
}
extern "C" long long one(long long *p, long long v)
{
    return __atomic_xor_fetch(p, v, 5);
}
