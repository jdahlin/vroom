/* An address computed as an integer has its constant in the access, as a pointer's: no `add x, x, #12` in front.
 *
 * Why: `(char *)p + 12` is a ptradd, which the lowering folds, and `(unsigned long)p + 12` an add with an i2p behind it,
 * which it did not.  A sum of integers may not become a ptradd (SPEC-vir 6.7), so the lowering folds both.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: load: ldr\tw0, \[x0, #12\]
 * MATCH: store: str\tw1, \[x0, #12\]
 * MATCH: largest: ldr\tw0, \[x0, #16380\]
 * MATCH: past: add\tx0, x0, #4, lsl #12\n\tldr\tw0, \[x0\]
 * MATCH: past_byte: add\tx0, x0, #1, lsl #12\n\tldrb\tw0, \[x0\]
 */
int load(unsigned long address)
{
    return *(int *)(address + 12);
}

void store(char *base, int value)
{
    *(int *)((unsigned long)base + 12) = value;
}

int largest(unsigned long address)
{
    return *(int *)(address + 16380);
}

/* a constant that the access cannot hold stays in the add: in a register it is an instruction more */
int past(unsigned long address)
{
    return *(int *)(address + 16384);
}

unsigned char past_byte(const unsigned char *bytes)
{
    return bytes[4096];
}
