/* -O0: a local that only ever holds its constant initializer is still read from its slot, and
 * the branch it decides stays, as clang's -O0: a debugger's `set var dbg = 1` takes effect and a
 * breakpoint on the call's line has code.
 *
 * Why: -O0 compiles what the source says; folding a local's value belongs to -O1 and up.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: f: \tmov[a-z]*\t-4\(%rbp\), %[re]ax\n\ttestl
 * TEXT: f: \tcallq\tprintf
 */
int printf(const char *, ...);
void f(void)
{
    int dbg = 0;
    if (dbg)
        printf("x");
}
