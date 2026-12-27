/* -Bsymbolic-functions: the library's calls and pointers reach its own function,
   whatever the program defines; its data is still the program's to replace */
int symbolic_data = 1;
static volatile int one = 1;
__attribute__((noinline)) int symbolic_function(void) { return one; }
int (*symbolic_pointer)(void) = symbolic_function;
int symbolic_run(void)
{
	int (*taken)(void) = symbolic_function;
	return symbolic_function() * 1000 + symbolic_pointer() * 100 + taken() * 10 + symbolic_data;
}
