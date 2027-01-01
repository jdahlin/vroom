/* An interpreter's dispatch reads its target in the jump, and makes the table's address without passing it on.
 *
 * Why: each operation calls something, which takes the register that held the table's address; it was made again behind
 * the call, moved to the register the next operation was said to find it in, and lost there at its call.  The target's
 * load was not folded either, the edge's moves standing between.  CPython's loop: 2 to 4 instructions for each of 246.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * COUNT: run: ^\tjmpq?\t\*%: 0..1
 * COUNT: run: ^\tjmpq?\t\*[^%]*\(%r[a-z0-9]+,%r[a-z0-9]+,8\): 4..5
 * COUNT: run: ^\tleaq\t[^,]*table[^,]*, : 5
 * NO-MATCH: run: leaq\t[^,]*table[^,]*, %r([a-z0-9]+)\n(\tmov[^\n]*\n)*\tmovq\t%r\1, %r[a-z0-9]+\n
 */
long add(long, long), subtract(long, long), multiply(long, long);
long run(const unsigned short *code, long *stack)
{
    static const void *const table[] = {&&op_add, &&op_subtract, &&op_multiply, &&op_push, &&op_end};
    unsigned operation, argument;
#define NEXT                                                                                                             \
    do {                                                                                                                 \
        union {                                                                                                          \
            unsigned short word;                                                                                         \
            struct {                                                                                                     \
                unsigned char code, argument;                                                                            \
            } op;                                                                                                        \
        } next = {*code++};                                                                                              \
        operation = next.op.code;                                                                                        \
        argument = next.op.argument;                                                                                     \
        goto *table[operation];                                                                                          \
    } while (0)
    NEXT;
op_add:
    stack[-2] = add(stack[-2], stack[-1]) + argument;
    stack--;
    NEXT;
op_subtract:
    stack[-2] = subtract(stack[-2], stack[-1]) - argument;
    stack--;
    NEXT;
op_multiply:
    stack[-2] = multiply(stack[-2], stack[-1]) ^ argument;
    stack--;
    NEXT;
op_push:
    *stack++ = add(argument, 1);
    NEXT;
op_end:
    return stack[-1];
}
