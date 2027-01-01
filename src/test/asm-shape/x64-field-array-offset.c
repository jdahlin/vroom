/* `object->digits[n - 1]` is one operand: the constant of the index and the field's place are one displacement.  And the
 * index that is counted up where it is used, `digits[n++] = x`, scales in the operand: the addition comes behind the store.
 *
 * Why: each was an lea and an addition, or a shift and a copy, in front of the access (CPython's integers, whose digits are
 * such an array: long_to_decimal_string_internal).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * MATCH: last: 20\(%rdi,%rsi,4\)
 * NO-MATCH: last: lea|add|sub
 * MATCH: last_two: 20\(%rdi,%rsi,4\)
 * MATCH: last_two: 16\(%rdi,%rsi,4\)
 * NO-MATCH: last_two: lea
 * MATCH: digits_split: 24\(%rdi,%\w+,4\)
 * NO-MATCH: digits_split: shl
 */
struct integer {
    long header[3];
    unsigned digits[1];
};
unsigned last(struct integer *x, long n) { return x->digits[n - 1]; }
unsigned last_two(struct integer *x, long n)
{
    return x->digits[n - 1] ^ x->digits[n - 2];
}
void digits_split(struct integer *x, unsigned long v)
{
    long n = 0;
    do {
        unsigned long rest = v / 1000000000;
        x->digits[n++] = (unsigned)(v - rest * 1000000000);
        v = rest;
    } while (v);
    x->header[0] = n;
}
