/* diag-flags: -std=c99 -Wno-error=implicit -Wno-int-conversion */
/* a warning that is an error by default, by its group: warnings of the first,
   nothing of the second, and the third stays */
static z;
int f(void) { return undeclared(); }
int *p = 5;
long *q = (int *)0;
