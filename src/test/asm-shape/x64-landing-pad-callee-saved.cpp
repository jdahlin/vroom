/* -O2: a value live into a catch handler stays in its callee-saved register, which the
 * unwinder restores to its value at the call; the landing pad clobbers only the caller-saved
 * registers, so the function saves rbx alone, not rbx and r12-r15, and spills nothing at the
 * pad.  (src/test/cxx/run/landing-pad-callee-saved.cpp runs it.)
 *
 * Why: CodeRabbit on #1211; the landing pad's constraint used to clobber every register.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fexceptions
 * TEXT: _Z4keepi: \tcallq\t__cxa_begin_catch@PLT\n\tmovq\t%rbx, %rdi\n\tcallq\t_Z3usei@PLT
 * NO-TEXT: _Z4keepi: %r12
 */
void work();
void use(int);

void keep(int x)
{
    int y = x * 3 + 1;
    try {
        work();
    } catch (...) {
        use(y);
    }
    use(y);
}
