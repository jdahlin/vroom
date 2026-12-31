/* A function that only reads its frame's address is inlined: it is the caller's frame then, as in clang and GCC.
 *
 * Why: it was a call each time.  CPython asks for the stack's depth this way at every call of a Python function
 * (_Py_get_machine_stack_pointer): 0.6 to 1 % of the cycles.  A return address, or a frame further up, needs the call.
 * Only compared, the address is a number that %rsp gives: %rbp stays a register for the function's values, where Clang
 * and GCC keep a frame pointer (the interpreter's function: 600 instructions more with one).  Passed on, somebody may
 * follow it to the caller's frame, and %rbp points there.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * COUNT: is_below: ^\tcallq?\t: 0
 * COUNT: is_below: %rbp: 0
 * COUNT: is_far: %rbp: 0
 * COUNT: left: %rbp: 0
 * COUNT: passes_on: ^\tmovq\t%rsp, %rbp: 1
 * COUNT: from: ^\tcallq?\tcaller_of: 1
 */
static inline unsigned long stack_pointer(void)
{
    return (unsigned long)__builtin_frame_address(0);
}
int is_below(unsigned long limit)
{
    return stack_pointer() < limit;
}
int is_far(unsigned long from)
{
    return stack_pointer() - from > 4096;
}
int left(unsigned long limit)
{
    return (int)((stack_pointer() - limit) / 1024);
}
void walk(void *);
void passes_on(void)
{
    walk((void *)stack_pointer());
}
void *caller_of(void)
{
    return __builtin_return_address(0);
}
void *from(void **where)
{
    *where = caller_of();
    return *where;
}
