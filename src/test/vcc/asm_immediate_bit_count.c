/* An immediate operand of assembly may be a count of a constant's bits, as in Linux's ilog2 and order_base_2
   (kernel/bounds.c), whose ways not taken are calls. */
int log_of(unsigned n);
#define LOG(n) (__builtin_constant_p(n) ? 63 - __builtin_clzll(n) : log_of(n))
#define ORDER(n) (__builtin_constant_p(n) ? (n) == 1 ? 0 : LOG((n) - 1) + 1 : log_of(n))

int main(void)
{
	__asm__ volatile("# %0 %1 %2" ::"i"(LOG(16)), "i"((unsigned long)ORDER(64UL)), "i"(__builtin_popcount(7)));
	return 0;
}
