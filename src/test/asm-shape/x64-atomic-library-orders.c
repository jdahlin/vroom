/* A call of libatomic is given the memory orders that the builtin is called with, as gcc and clang do.
 *
 * Why: the library of atomic objects passed sequentially consistent always, which is right but
 * slower where libatomic has the weaker instruction, and gcc's own test looks at the orders
 * (gcc.dg/atomic-generic.c).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * TEXT: load: (xorl\s+%ecx, %ecx|movl\s+\$0, %ecx)
 * TEXT: store: movl\s+\$3, %ecx
 * TEXT: exchange: movl\s+\$4, %r8d
 * TEXT: compare: movl\s+\$4, %r8d
 * TEXT: compare: movl\s+\$2, %r9d
 * TEXT: sixteen: movl\s+\$2, %esi
 */
#ifdef __cplusplus
extern "C" {
#endif
struct words { long word[4]; };
void load(struct words *p, struct words *to) { __atomic_load(p, to, __ATOMIC_RELAXED); }
void store(struct words *p, struct words *from) { __atomic_store(p, from, __ATOMIC_RELEASE); }
void exchange(struct words *p, struct words *from, struct words *to)
{
    __atomic_exchange(p, from, to, __ATOMIC_ACQ_REL);
}
_Bool compare(struct words *p, struct words *expected, struct words *desired)
{
    return __atomic_compare_exchange(p, expected, desired, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}
__int128 sixteen(__int128 *p) { return __atomic_load_n(p, __ATOMIC_CONSUME); }
#ifdef __cplusplus
}
#endif
