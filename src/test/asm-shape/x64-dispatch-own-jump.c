/* The two ways of an interpreter's `if` each have a dispatch.
 *
 * Why: which operation comes next depends on the way, and with one jump for both the processor guessed it wrong twice
 * as often where the jump stood in other 64 bytes than the place the ways met: CPython's recursive functions took 4 to
 * 8% more cycles in half of the layouts (vir/pass/tail-duplication.cpp).
 *
 * TARGET: x86_64-linux-gnu aarch64-linux-gnu
 * LEVEL: -O2 -O3
 * COUNT: run: ^\t(jmpq?\t\*|br\tx): 4
 */
int other(int);
long run(const unsigned short *code, long *stack)
{
    static const void *const table[] = {&&op_jump_if, &&op_push, &&op_end};

    goto *table[*code & 255];
op_jump_if:
    if (*--stack)
        code += *code >> 8;
    else
        other(1);
    code++;
    goto *table[*code & 255];
op_push:
    *stack++ = *code++ >> 8;
    goto *table[*code & 255];
op_end:
    return stack[-1];
}
