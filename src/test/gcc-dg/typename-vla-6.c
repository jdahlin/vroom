/*% xfail stage=compile why=a variable length array in a structure, a GCC extension clang does not have either */
/* { dg-do run } 
 * { dg-options "-std=gnu99" }
 * */



int
main (void)
{
	int a = 1;
	char tmp[2];
	if ((++a, sizeof(*((struct { char (*x)[a]; }){ &tmp }).x)) != 2)
 		__builtin_abort ();
}


