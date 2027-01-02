/* The frame of arm64 Windows, each instruction with its unwind code, the
 * pages of a large one touched in order before the stack is used, a
 * thread-local variable through the TEB (x18) and an imported
 * variable.
 *
 * TARGET: aarch64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -fms-extensions
 * MATCH: keeps: \.seh_proc\tkeeps\n\tstp\tx29, x30, \[sp, #-16\]!\n\t\.seh_save_fplr_x\t16\n
 * MATCH: keeps: \tstr\tx21, \[sp, #16\]\n\t\.seh_save_reg\tx21, 16\n
 * MATCH: keeps: \t\.seh_startepilogue\n(?:.*\n)*?\t\.seh_endepilogue\n\tret\n\t\.seh_endproc
 * MATCH: large: \t\.seh_endprologue\n\tmov\tx16, #4\n
 * MATCH: thread: \tldr\tx\d+, \[x18, #88\]\n
 * MATCH: thread: :secrel_lo12:variable
 * MATCH: imported: :lo12:__imp_outside
 * WITHOUT: leaf: \.seh_proc
 */
int outer(int);
void use(char *);
__declspec(dllimport) extern int outside;
_Thread_local int variable;
int keeps(int a, int b)
{
    int c = outer(a);
    return outer(b) + c + b + a;
}
void large(void)
{
    char bytes[20000];
    use(bytes);
}
int thread(void)
{
    return variable;
}
int imported(void)
{
    return outside;
}
int leaf(int a)
{
    return a + 1;
}
