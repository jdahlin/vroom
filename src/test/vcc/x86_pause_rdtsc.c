/* x86: __builtin_ia32_pause and __builtin_ia32_rdtsc in C */
int main(void)
{
	unsigned long long a = __builtin_ia32_rdtsc();

	for (int i = 0; i < 4; i++)
		__builtin_ia32_pause();
	return !(__builtin_ia32_rdtsc() > a);
}
