/* A compare's result as a number: `xor r, r` in front of the compare, then setcc alone.  setcc and
 * movzbl waited for the last writer of the register: each descent of the tree for the one before
 * it, whose loads miss the cache, 2.5 times clang's time for a tree of 128 MiB.  A register that
 * the compare reads cannot be cleared before it.
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: descend: \txorl\t%(\w+), %\1\n\tcmpl\t%edx, \(%rdi,%rax,4\)\n\tsetb
 * NO-MATCH: descend: \tmovzbl
 * MATCH: less: \txorl\t%eax, %eax\n\tcmpl\t%esi, %edi\n\tsetl\t%al\n
 * MATCH: result_is_operand: \tset\w+\t%al\n\tmovzbl\t%al, %eax
 */
unsigned long descend(const unsigned *t, unsigned long n, unsigned k)
{
	unsigned long i = 1;

	while (i <= n)
		i = 2 * i + (t[i] < k);
	return i;
}

int less(int a, int b)
{
	return a < b;
}

int call(void);
int result_is_operand(void)
{
	return call() > 5;
}
