/* An address computed as an integer has its constant in the access, as a pointer's: no `add x, x, #12` in front.
 *
 * Why: `(char *)p + 12` is a ptradd, which the lowering folds, and `(unsigned long)p + 12` an add with an i2p behind it,
 * which it did not.  A sum of integers may not become a ptradd (SPEC-vir 6.7), so the lowering folds both.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: load: ldr\tw0, \[x0, #12\]
 * MATCH: store: str\tw1, \[x0, #12\]
 */
int load(unsigned long address)
{
    return *(int *)(address + 12);
}

void store(char *base, int value)
{
    *(int *)((unsigned long)base + 12) = value;
}
