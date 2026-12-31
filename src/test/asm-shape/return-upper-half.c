/* The upper half of a 32-bit result is unspecified: a value made of 32 bits is returned as it is, not extended first.
 *
 * Why: the extension was a `movl %eax, %eax`, which no processor removes: 840 in CPython, on the way out of
 * `PyDict_Contains` among others.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * NO-MATCH: contains: movl\s+%eax, %eax
 * MATCH: wide: movl\s+%eax, %eax
 */
long lookup(const void *, long, void **);

static int known(const void *p, long k, long hash)
{
    void *found;
    long at = lookup(p, k + hash, &found);
    if (at == -3)
        return -1;
    return at != -1 && found;
}

int contains(const void *p, long k)
{
    long hash = lookup(p, k, 0);
    if (hash == -1)
        return -1;
    return known(p, k, hash);
}

unsigned half(void);
unsigned long wide(void) { return half(); }
