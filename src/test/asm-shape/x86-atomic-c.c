/* C's atomic operations have the memory order that is asked for, and a sum is one instruction.
 *
 * Why: C made every access sequentially consistent, a release store an exchange, and x += v of an _Atomic object
 * a loop around a compare and exchange.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * NO-MATCH: release: xchg
 * MATCH: consistent: xchgl
 * MATCH: sum: lock xaddl
 * NO-MATCH: sum: cmpxchg
 * MATCH: after: lock xaddl
 * NO-MATCH: after: cmpxchg
 */
_Atomic int a;
void release(int v)
{
    __c11_atomic_store(&a, v, __ATOMIC_RELEASE);
}
void consistent(int v)
{
    a = v;
}
int sum(int v)
{
    return a += v;
}
int after(void)
{
    return a++;
}
