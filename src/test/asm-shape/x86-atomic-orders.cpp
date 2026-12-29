/* A relaxed or release store is a mov on x86-64: only a sequentially
 * consistent one is an xchg, which waits for every store before it.  An order
 * that is a parameter, as std::atomic_ref::store's is, is known once the
 * wrapper is inlined.  The address folds into the access as an ordinary one's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * COUNT: _Z7relaxedPii: xchg|j: 0
 * COUNT: _Z7releasePii: xchg|j: 0
 * COUNT: _Z10sequentialPii: xchg: 1
 * COUNT: _Z7unknownPiii: xchg: 1
 * COUNT: _Z6unlockPi: xchg: 0
 * MATCH: _Z6loadedPi: \tmovl\t4\(%rdi\), %eax\n
 * COUNT: _Z6loadedPi: \n\t(add|lea|mov): 1
 */
inline void store(int *p, int v, int order)
{
    __atomic_store(p, &v, order);
}
void relaxed(int *p, int v)
{
    store(p, v, __ATOMIC_RELAXED);
}
void release(int *p, int v)
{
    store(p, v, __ATOMIC_RELEASE);
}
void sequential(int *p, int v)
{
    store(p, v, __ATOMIC_SEQ_CST);
}
void unknown(int *p, int v, int order)
{
    __atomic_store_n(p, v, order);
}
void unlock(int *p)
{
    __sync_lock_release(p);
}
int loaded(int *p)
{
    return __atomic_load_n(p + 1, __ATOMIC_ACQUIRE);
}
