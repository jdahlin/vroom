/* a shared object (ifunc_shared.x86_64-lib.c) with ifuncs of its own.  Nothing in it has a version, so it has no
   DT_VERSYM either: ld.so crashed on one without the versions its entries are indices of. */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
	char path[4096];
	snprintf(path, sizeof path, "%s", argv[0]);
	strcpy(strrchr(path, '.'), "-lib.so");
	void *library = dlopen(path, RTLD_NOW);
	if (!library) {
		printf("%s\n", dlerror());
		return argc;
	}
	int (*call_all)(int) = (int (*)(int))dlsym(library, "call_all");
	int (*exported)(int) = (int (*)(int))dlsym(library, "exported_ifunc");
	int (**table)(int) = (int (**)(int))dlsym(library, "table");
	printf("%d %d %d\n", call_all(1), exported(21), table[1] == exported);
	return 0;
}
