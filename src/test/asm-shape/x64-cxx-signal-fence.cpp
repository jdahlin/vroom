/* C++: a signal fence is a compiler barrier: accesses stay on their side of it, and it is
 * no instruction.
 *
 * Why: C dropped the fence altogether, so the first store here was deleted and the second
 * load reused the first; C++ built it as a full fence (mfence).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: _Z6storesv: \$1, g\(%rip\)
 * NO-TEXT: mfence
 */
int g;
void stores(void)
{
    g = 1;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    g = 2;
}
int loads(void)
{
    int a = g;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    return a + g;
}
