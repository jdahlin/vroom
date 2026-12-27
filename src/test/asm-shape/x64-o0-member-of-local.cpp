/* -O0: a member of a local object is an %rbp operand (-24(%rbp)), as clang's -O0 and as C's
 * walker gives it, not leaq -32(%rbp), %rcx and then 8(%rcx).  C++'s builder made the member's
 * address ptradd $1, 8, which fold-constants kept (it leaves pointer results to the linker); a
 * slot's address plus a constant is now the constant $1+8.
 *
 * Why: Zen forwards a store to a load of the same base and displacement without delay (memory
 * renaming), not to a load through a register computed from %rbp; nlohmann/json's libc++
 * transactions (vector<char>::_ConstructTransaction) wrote and read their fields so at -O0.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: _Z1fl: \tmovq\t%rax, -\d+\(%rbp\)
 * NO-TEXT: _Z1fl: \tleaq\t-\d+\(%rbp\)
 */
struct T {
    long a, b, c;
};
long g(long);
long f(long x)
{
    T t;
    t.a = x;
    t.b = x + 1;
    return g(t.b);
}
