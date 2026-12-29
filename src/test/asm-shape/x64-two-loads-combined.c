/* Of two loads that an operation combines, the last stays in memory and the other's register is the
 * result's: no copy, and no lea of two registers.
 *
 * Why: the result took the first operand's register, which was the load that had gone to memory
 * (`s += p[i]` and `s ^= p[i]`, whose s is read last).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: sum: \taddl\ts\(%rip\), %e
 * WITHOUT: sum: lea
 * TEXT: parity: \txorl\ts\(%rip\), %e
 * NO-TEXT: parity: mov[lq]\t%[er]ax, %[er]cx
 */
int s;
void sum(int *p, int i)
{
    s += p[i];
}
void parity(int *p, int i)
{
    s ^= p[i];
}
