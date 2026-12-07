/* A zero extension whose result is wanted in the operand's own register (an argument in rdi)
 * while the operand lives on (a later sign extension of it): the operand moves to a free
 * register and the extension is made in place, "movl %edi, %edi", one move, instead of
 * extending into another register and moving that into rdi
 * (vir/register-allocation.cpp, alloc_insn_assign: in place, zlib's inflate_fast shift count).
 *
 * TARGET: x86_64-linux-gnu
 * NO-TEXT: keep: movl\t%edi, %eax
 * TEXT: keep: movl\t%edi, %edi
 */
void use(unsigned long);
long keep(int n, long m)
{
    use((unsigned)n);
    return m + n;
}
