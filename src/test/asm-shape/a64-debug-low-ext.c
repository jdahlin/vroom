/* -g: an extension of which only the low half is read gets no location from its register.
 *
 * Why: arm64 emits nothing for it in its operand's register, so the upper half there is not
 * x's.  x19 would hold x across the call (DW_OP_reg19 is byte 99).
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -g
 * NO-MATCH: f: \.byte\t1, 99\n
 */
unsigned long get(void);
void other(void);
unsigned f(void)
{
    unsigned long x = (unsigned)get();

    other();
    return x;
}
