/* A tail call keeps the frame's rows of the unwind table aside only where code with that frame
 * follows it, and where its epilogue changes a row.
 *
 * Why: a function that is one jump had .cfi_remember_state and .cfi_restore_state, nothing between
 * them, in every such function's .eh_frame; BOLT takes a row at offset 0 for the function's initial
 * state, and stopped at this one.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * NO-MATCH: jump: cfi_remember_state
 * NO-MATCH: jump: cfi_restore_state
 * NO-MATCH: at_end: cfi_remember_state
 * NO-MATCH: at_end: cfi_restore_state
 * MATCH: at_end: cfi_def_cfa_offset 8
 * MATCH: before_code: cfi_restore_state
 */
int target(int);
void other();
extern "C" int jump(int x) { return target(x); }
extern "C" int at_end(int x)
{
    other();
    return target(x);
}
extern "C" int before_code(int x, int y)
{
    other();
    if (x)
        return target(y);
    other();
    return x * y;
}
