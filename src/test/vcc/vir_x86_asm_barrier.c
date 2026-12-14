/* vcc-requires: cpu=x86_64 hosted */
/* asm statements VIR keeps as barriers (no fallback to the direct emitter):
   an empty template with register inputs and a memory clobber
   (PartitionAlloc's), int3 and ud2 (PA_IMMEDIATE_CRASH), pause, nop. */
#if defined(__x86_64__) && defined(__linux__)
#include <signal.h>
#include <string.h>

static volatile int traps;

static void on_trap(int sig)
{
	(void)sig;
	traps++;
}

__attribute__((noinline)) int keep(int *p, int n)
{
	int s = 0;
	for (int i = 0; i < n; i++) {
		s += p[i];
		__asm__ __volatile__("" : : "r"(p) : "memory");
	}
	return s;
}

__attribute__((noinline)) int check(int v)
{
	if (v < 0) {
		__asm__ volatile("int3");
		__asm__ volatile("ud2");
		__builtin_unreachable();
	}
	return v * 2;
}

__attribute__((noinline)) int spin(int n)
{
	int k = 0;
	while (k < n) {
		__asm__ volatile("pause");
		__asm__ volatile("nop;" ::: "cc");
		k++;
	}
	return k;
}

__attribute__((noinline)) int breakpoint(int v)
{
	__asm__ volatile("int3");
	return v + 1;
}

int main(void)
{
	int a[4] = {1, 2, 3, 4};
	struct sigaction sa;

	memset(&sa, 0, sizeof sa);
	sa.sa_handler = on_trap;
	sigaction(SIGTRAP, &sa, 0);
	if (keep(a, 4) != 10)
		return 1;
	if (check(21) != 42)
		return 2;
	if (spin(5) != 5)
		return 3;
	if (breakpoint(6) != 7 || traps != 1)
		return 4;
	return 0;
}
#else
int main(void)
{
	return 0;
}
#endif
