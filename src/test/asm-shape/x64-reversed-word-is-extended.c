/* bswapl and roll write zeros above their 32 bits, as every operation on 32 bits does.
 *
 * Why: a result behind one was extended by a movl of its register to itself, one more instruction
 * for each number read in the other byte order.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * TEXT: swapped: \tbswapl\t%eax\n
 * NO-TEXT: swapped: \tmovl\t%eax, %eax
 * TEXT: rotated: \trol?l\t
 * NO-TEXT: rotated: \tmovl\t%eax, %eax
 */
unsigned long swapped(const unsigned *p)
{
    return __builtin_bswap32(*p);
}
unsigned long rotated(const unsigned *p)
{
    return *p << 7 | *p >> 25;
}
