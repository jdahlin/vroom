/* -g: a load folded into its compare makes no register, so x has no register location.
 *
 * Why: the allocator's register for x is never written, and the debugger would show what was
 * in it before (PLAN-debuginfo D5d).  p's list (DW_OP_reg5) is the only one.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -g
 * MATCH: f: \.byte\t1, 85\n
 * NO-MATCH: f: \.byte\t1, 80\n
 */
int f(const unsigned *p)
{
    unsigned x = *p;
    return x == 7;
}
