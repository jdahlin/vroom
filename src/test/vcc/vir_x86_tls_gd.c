/* General-dynamic TLS through VIR (-fPIC on x86-64): each access a call to
   __tls_get_addr, with values live across it, an extern variable, a returned
   address; the linker relaxes the sequences in the executable. */
/* vcc-flags: -fPIC */
#include "vir_x86_tls.c"

#if defined(__linux__) && defined(__x86_64__)
__thread int counter;
extern __thread long other;
__thread long other = 5;

__attribute__((noinline)) int *counter_address(void)
{
	return &counter;
}

__attribute__((noinline)) int bump(int k, int m)
{
	int t = k * 3;
	counter += t;
	other += m;
	return counter + t + (int)other;
}

__attribute__((constructor)) static void check(void)
{
	int s = 0;
	for (int i = 0; i < 10; i++)
		s += bump(i, i + 1);
	if (s != 900 || counter != 135 || other != 60 || counter_address() != &counter)
		__builtin_abort();
}
#endif
