/* ifuncs of a shared object: a hidden one through an IRELATIVE slot, an exported one by name */
static int plus_one(int x) { return x + 1; }
static int times_two(int x) { return x * 2; }
static int (*resolve_hidden(void))(int) { return plus_one; }
static int (*resolve_exported(void))(int) { return times_two; }

__attribute__((visibility("hidden"))) int hidden_ifunc(int) __attribute__((ifunc("resolve_hidden")));
int exported_ifunc(int) __attribute__((ifunc("resolve_exported")));

int (*table[])(int) = { hidden_ifunc, exported_ifunc };

int call_all(int x)
{
	return hidden_ifunc(x) * 1000 + exported_ifunc(x) * 100 + table[0](x) * 10 + table[1](x);
}
