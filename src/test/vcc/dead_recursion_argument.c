/* An argument that a tail recursion only passes on (`unused`) is a value that the loop it becomes carries, and
   dead-params drops it.  vir-equiv runs the function before and after each pass, at -O1 too.  Not inlined: one that
   may be is optimized twice, and the pass has nothing left the second time. */
extern int printf(const char *, ...);
extern void abort(void);
static int calls;
__attribute__((noinline)) int count(int unused, int left, unsigned short family,
				    unsigned short kind)
{
	if (!left)
		return 0;
	if (kind == 0xffff)
		return 0;
	if (calls >= 3)
		abort();
	calls++;
	return count(unused, left, family, (unsigned short)0xffff);
}
int main(void)
{
	printf("%d", count(1, 5, 0, 0));
	printf(" %d\n", calls);
	printf("%d", count(2, 0, 0, 7));
	printf(" %d\n", calls);
	printf("%d", count(3, 1, 9, 8));
	printf(" %d\n", calls);
	return 0;
}
