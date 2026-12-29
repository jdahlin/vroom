/* What only changes the bits that a truncation drops is not made, and an atomic load of fewer bytes has zeros above.
 *
 * Why: V8 makes a full pointer of a compressed one, (cage base | value), whose low half is zeros in the base, and then
 * reads a small integer from the low half; its instance types are relaxed atomic loads of 16 bits.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * NO-MATCH: length: base
 * NO-MATCH: length: orq|addq
 * COUNT: type: movzwl: 1
 */
extern unsigned long base;
inline unsigned long cage()
{
    unsigned long b = base;
    __builtin_assume((b & 0xffffffff) == 0);
    return b;
}
extern "C" int length(unsigned *p)
{
    unsigned long v = *p | cage();
    return static_cast<int>(v) >> 1;
}
extern "C" bool type(unsigned short *p)
{
    return __atomic_load_n(p, __ATOMIC_RELAXED) == 2120;
}
