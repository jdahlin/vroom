//% skip when=os:emscripten why=WebAssembly has no cycle counter: the builtin is 0, as clang's
// [ext:clang_builtin_functions] __builtin_readcyclecounter(): rdtsc or
// CNTVCT_EL0, read anew at each call
int main(void)
{
	unsigned long long first = __builtin_readcyclecounter(), next = first;
	for (long i = 0; i < 100000000 && next == first; i++)
		next = __builtin_readcyclecounter();
	return next == first;
}
