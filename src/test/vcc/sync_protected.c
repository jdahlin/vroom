/* A __sync_* call may name the variables it protects after its operands; they are ignored and not evaluated */
int i, order, calls;
static int count(void) { return ++calls; }
int main(void)
{
	if (__sync_fetch_and_add(&i, 1, order) != 0 || __sync_add_and_fetch(&i, 1, 2, 3) != 2)
		return 1;
	if (!__sync_bool_compare_and_swap(&i, 2, 5, order, calls) || i != 5)
		return 2;
	if (__sync_lock_test_and_set(&i, 3, count()) != 5 || i != 3)
		return 3;
	__sync_lock_release(&i, order);
	return i || calls;
}
