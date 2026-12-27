/* the program of symbolic-lib.c, which defines the library's function and object again */
#include <stdio.h>
int symbolic_data = 2;
int symbolic_function(void) { return 2; }
int symbolic_run(void);
int main(void)
{
	printf("%d\n", symbolic_run());
	return 0;
}
