/* The fields of an object that may be another module's take its address from the GOT once, and are operands of that:
 * each access of C's loaded the address again and added the field's offset in an instruction of its own.
 *
 * Why: CPython's state is one object, _PyRuntime, whose fields the allocator, the interpreter and the locks read.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -fPIC
 * LEVEL: -O1 -O2 -O3
 * COUNT: call: GOTPCREL: 1
 * COUNT: call: ^\tmovq\t88[08]\(%r..\), %r..$: 2
 * COUNT: store: GOTPCREL: 1
 * COUNT: store: ^\t(leaq|addq): 0
 */
struct state {
    char before[880];
    void *context;
    void *(*make)(void *, long);
    long made;
};
extern struct state state;
void *call(long n)
{
    return state.make(state.context, n);
}
void store(void)
{
    state.made = 5;
    state.context = 0;
}
