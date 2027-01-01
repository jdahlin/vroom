/* diag-flags: -Wall -Werror -Wno-error=unused */
/* -Wno-error=GROUP is about its subgroups too: only the escape is an error */
void f(int a) { a == 1; int b; }
char *s = "\q";
