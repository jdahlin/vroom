/* Each computed goto of a function jumps by itself, and what the interpreter carries from one operation to
 * the next stays in its registers.
 *
 * Why: CPython's _PyEval_EvalFrameDefault had one indirect jump for its 245 operations, and stored its
 * instruction and stack pointers in front of it, for each operation to load again (clang: 225 jumps, no
 * stores).  With both gone its interpreter takes 10 to 30 % fewer cycles.
 *
 * The table's addresses are the operations' own: each used to be a jmp to one, two jumps an operation.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * COUNT: run: ^\tjmpq?\t\*: 5
 * COUNT: run: ^\tjmpq?\t\.: 0
 * NO-OPERAND: run: \(%rsp\)
 */
extern "C" long run(const unsigned char *code, long *stack, long top)
{
    static const void *const labels[] = {&&add, &&push, &&duplicate, &&skip,
                                         &&halt};

    goto *labels[*code++];
add:
    top += *--stack;
    goto *labels[*code++];
push:
    *stack++ = top;
    top = *code++;
    goto *labels[*code++];
duplicate:
    *stack++ = top;
    goto *labels[*code++];
skip:
    code += top;
    goto *labels[*code++];
halt:
    return top;
}
