/* zlib 1.4's compress_block (trees.c), reduced: a value with no register of its own choice took
 * the lowest free register, rcx first, which the shift count of a later instruction needs, so
 * the bit count was loaded elsewhere and moved into rcx before each shift.  The allocator now
 * leaves a register that an operation other than a call fixes for an operand (rcx for a
 * shift) to the values that want it, when there is a choice (vir/register-allocation.cpp,
 * operation_fixed).
 *
 * TARGET: x86_64-linux-gnu
 * NO-TEXT: lit: movq\t%\w+, %rcx
 * TEXT: lit: movl\t8\(%rdi\), %ecx
 */
typedef struct { unsigned short code, len; } ct;
typedef struct { unsigned long buf; int valid; } S;
void lit(S *s, const ct *tree, unsigned c)
{
    const ct *p = tree + c;
    unsigned v = p->code;
    if (s->valid > 16 - p->len) {
        s->buf = v;
        s->valid = 0;
    } else {
        s->buf |= (unsigned long)v << s->valid;
        s->valid += p->len;
    }
}
