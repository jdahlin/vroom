/* diag-flags: -Wno-everything */
/* also those that are errors by default, and those of no group */
static z;
int *p = 5;
int f(void) { return undeclared() + 'abcde'; }
struct S { int a };
int g(void) { return; }
int h(void) { return missing; }
