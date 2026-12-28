/* vcc-flags: -std=gnu89 */
/* `restrict` is C99's: in C90 it is an identifier (llvm-test-suite's espresso has a variable of that name),
   and the GNU spelling is the keyword */
static int read_through(int *__restrict p)
{
	int restrict = *p;
	return restrict;
}
static inline int twice(int restrict)
{
	return 2 * restrict;
}
int main(void)
{
	int x = 21;
	return twice(read_through(&x)) != 42;
}
