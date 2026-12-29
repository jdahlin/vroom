/* `x & 0xffffffff` is a movl, and none where the bits are shifted down: shrl reads no others.
 *
 * Why: the mask is an immediate of no instruction, so it was a constant in a register and an andq
 * (all of md5's 64 rotations, whose words are unsigned long).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * TEXT: masked: \tmovl\t%edi, %eax\n
 * NO-TEXT: masked: \$-1|and
 * TEXT: rotated: \tshrl\t\$20, %e
 * NO-TEXT: rotated: \$-1|and|movl
 * a mask with another reader is kept for that
 * TEXT: both: \tmovl\t%e\w+, %e
 */
unsigned long masked(unsigned long x)
{
    return x & 0xffffffff;
}
unsigned long rotated(unsigned long x)
{
    return x << 12 | (x & 0xffffffff) >> 20;
}
unsigned long both(unsigned long x)
{
    unsigned long low = x & 0xffffffff;
    return (low >> 7) + low;
}
