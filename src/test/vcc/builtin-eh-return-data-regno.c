/* __builtin_eh_return_data_regno(N): the DWARF number of the register that
 * passes exception data N (0 or 1) to a landing pad, a constant (x86-64:
 * rax, rdx; arm64: x0, x1): in an array bound, a static initializer, and as
 * a run-time argument. */
#include <stdio.h>

#if !__has_builtin(__builtin_eh_return_data_regno)
#error "__has_builtin"
#endif

static int table[__builtin_eh_return_data_regno(1) + 2] = {
	__builtin_eh_return_data_regno(0),
	__builtin_eh_return_data_regno(1),
};

static __attribute__((noinline)) int pick(int n)
{
	return n * 10;
}

int main(void)
{
	printf("%d %d %d %d\n", (int)(sizeof table / sizeof table[0]), table[0], table[1],
	       pick(__builtin_eh_return_data_regno(1)));
	return 0;
}
