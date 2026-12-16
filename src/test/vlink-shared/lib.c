/* the shared library of app.c: preemptible and hidden definitions, relocated data,
   imports from libc and from the program, a weak undefined, constructors */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
int lib_data = 7;
__thread int lib_tls __attribute__((tls_model("initial-exec"))) = 4;
int *lib_ptr = &lib_data;
static int hidden_counter;
__attribute__((visibility("hidden"))) int secret(void) { return ++hidden_counter; }
int lib_hook(void) { return 1; }
static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
int (*lib_cmp)(const void *, const void *) = cmp;
extern int app_value;
extern int missing __attribute__((weak));
static void __attribute__((constructor)) init(void) { puts("lib ctor"); }
static void __attribute__((destructor)) fini(void) { puts("lib dtor"); }
int lib_run(void) {
	printf("tls=%d\n", ++lib_tls);
	int v[3] = {3, 1, 2};
	qsort(v, 3, sizeof *v, lib_cmp);
	char buf[32];
	snprintf(buf, sizeof buf, "%d%d%d", v[0], v[1], v[2]);
	printf("%s len=%zu hook=%d data=%d/%d app=%d weak=%d s=%d\n", buf, strlen(buf), lib_hook(), lib_data, *lib_ptr, app_value, &missing != 0, secret());
	return lib_data;
}
