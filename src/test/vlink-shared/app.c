/* a program and its shared library (lib.c), both built by v++: the library sees the
   program's symbols and the program the library's data */
#include <stdio.h>
extern int lib_data;
int lib_run(void);
int app_value = 42;
extern __thread int lib_tls;
int lib_hook(void) { return 99; }
int main(void)
{
	lib_data = 11;
	lib_tls = 6;
	int r = lib_run();
	printf("%d\n", r);
	return r != 11;
}
