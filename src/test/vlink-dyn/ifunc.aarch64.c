/* ifuncs defined in the executable: a static and a global one, called, taken by address (code and data) and
   compared; each is a PLT entry whose slot gets an R_AARCH64_IRELATIVE relocation */
#include <stdio.h>

static int impl_a(int x) { return x + 1; }
static int impl_b(int x) { return x * 2; }
static int (*resolve_local(void))(int) { return impl_a; }
static int (*resolve_global(void))(int) { return impl_b; }

static int local_ifunc(int) __attribute__((ifunc("resolve_local")));
int global_ifunc(int) __attribute__((ifunc("resolve_global")));

int (*volatile data_pointer)(int) = global_ifunc;	/* writable data: an address of the PLT entry */
static int (*const table[])(int) = { local_ifunc, global_ifunc };

int main(void)
{
	int (*code_pointer)(int) = local_ifunc;

	printf("%d %d\n", local_ifunc(4), global_ifunc(4));
	printf("%d %d\n", code_pointer(10), data_pointer(10));
	printf("%d %d\n", table[0](1), table[1](1));
	printf("same %d\n", data_pointer == table[1]);
	return 0;
}
