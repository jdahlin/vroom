/* zlib 1.4's inflate_fast decoding (inffast.c), reduced.  hold, the bit buffer, was
 * computed into rcx, which every shift's count needs, so each shift moved hold aside and
 * its count through a third register.  A value now avoids a register that a later
 * instruction of its block needs for another operand while it lives
 * (vir/register-allocation.cpp, alloc_registers_fixed_ahead).
 *
 * TARGET: x86_64-linux-gnu
 * NO-TEXT: dec: leaq\t\(%\w+,%\w+,1\), %rcx
 * TEXT: dec: \tshrq\t%cl, %r
 */
typedef struct { unsigned char op, bits; unsigned short val; } code;
unsigned char *dec(const code *lcode, const unsigned char *in, unsigned char *out,
                   unsigned char *end, unsigned long hold, unsigned bits, unsigned long lmask)
{
    do {
        if (bits < 15) {
            hold += (unsigned long)(*in++) << bits; bits += 8;
            hold += (unsigned long)(*in++) << bits; bits += 8;
        }
        const code *here = lcode + (hold & lmask);
        unsigned op = here->bits;
        hold >>= op;
        bits -= op;
        op = here->op;
        if (op == 0)
            *out++ = (unsigned char)here->val;
        else if (op & 16)
            *out++ = 1;
        else
            break;
    } while (out < end);
    return out;
}
