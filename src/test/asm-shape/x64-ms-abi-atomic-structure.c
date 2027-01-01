/* #2137: an _Atomic structure takes one argument position of Microsoft's convention, as the
 * structure without it and as GCC has it; clang gives each member one of its own.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: eight: \tmovl\t%edx, %eax\n
 * MATCH: three: \tmovl\t%edx, %eax\n
 * MATCH: sixteen: \tmovl\t%edx, %eax\n
 */
typedef _Atomic(struct { int a, b; }) Eight;
typedef _Atomic(struct { char a[3]; }) Three;
typedef _Atomic(struct { long a, b; }) Sixteen;

__attribute__((ms_abi)) int eight(Eight s, int n)
{
	return n;
}

__attribute__((ms_abi)) int three(Three s, int n)
{
	return n;
}

__attribute__((ms_abi)) int sixteen(Sixteen s, int n)
{
	return n;
}
