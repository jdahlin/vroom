/* A machine mode that the type cannot have is an error, not ignored. */
typedef int unknown __attribute__((mode(foo)));
typedef int no_complex __attribute__((mode(DC)));
typedef float no_integer __attribute__((mode(SI)));
typedef float no_complex_either __attribute__((mode(SC)));
typedef int *pointer __attribute__((mode(SI)));
typedef struct Q { int i; } __attribute__((mode(QI))) record;
typedef _Complex float fine __attribute__((mode(DC)));
int member(int x __attribute__((mode(SF))));
