/* The atomic builtins take the objects and memory orders that clang does, and _Atomic is in the names of types */
struct S { int a, b; };
struct Incomplete;
int i, *p;
const int ci = 1;
float f;
long double ld;
struct S s, s2;
unsigned _BitInt(37) bits;
struct Incomplete *incomplete;
_Atomic int ai;
const _Atomic int cai = 1;
_Atomic float af;

void orders(void)
{
	__atomic_load_n(&i, 3);
	__atomic_load_n(&i, -1);
	__atomic_store_n(&i, 1, 2);
	__atomic_fetch_add(&i, 1, 6);
	__atomic_clear(&i, 2);
	__atomic_test_and_set(&i, 5);
	__atomic_compare_exchange_n(&i, p, 1, 0, 7, 8);
	__c11_atomic_compare_exchange_strong(&ai, p, 1, 5, 3);
}

void objects(void)
{
	__atomic_load_n(&ci, 5);
	__atomic_store_n(&ci, 1, 5);
	__atomic_test_and_set(&ci, 5);
	__atomic_fetch_add(&f, 1, 5);
	__atomic_fetch_max(&f, 1, 5);
	__atomic_fetch_and(&f, 1, 5);
	__atomic_fetch_and(&p, 1, 5);
	__atomic_fetch_max(&p, p, 5);
	__atomic_fetch_add(&bits, 1, 5);
	__atomic_load_n(&s, 5);
	__atomic_load_n(incomplete, 5);
	__atomic_load(&s, &i, 5);
	__atomic_store(&s, &s2, 5);
	__c11_atomic_load(&i, 5);
	__c11_atomic_store(&cai, 1, 5);
	__c11_atomic_fetch_and(&af, 1, 5);
	__sync_fetch_and_add(&f, 1);
	__sync_fetch_and_add(&ci, 1);
	__sync_lock_release(&f);
}
