/* diag-flags: -pedantic */
/* the pragmas have the groups and the default errors too */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wint-conversion"
int *p = 5;
#pragma clang diagnostic warning "-Wint-conversion"
int *q = 5;
#pragma clang diagnostic pop
int *r = 5;
#pragma clang diagnostic ignored "-Wgnu"
int f(int a) { return a ?: 1; }
#pragma clang diagnostic ignored "-Wpedantic"
_Static_assert(_Generic(1, int: 1), "");
int g(int a) { return ({ a; }); }
