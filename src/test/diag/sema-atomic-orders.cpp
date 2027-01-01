// The memory orders of a comparison are named as clang names them: the success's and the failure's
void f(int *object, int *expected)
{
	__atomic_compare_exchange_n(object, expected, 1, false, 7, 5);
	__atomic_compare_exchange_n(object, expected, 1, false, 5, 3);
	__atomic_store_n(object, 1, 2);
	(void)__atomic_load_n(object, 3);
}
