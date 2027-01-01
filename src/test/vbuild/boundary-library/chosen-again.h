// Read each time it is included, as <assert.h> is.
#undef chosen_check
#define chosen_check(x) ((void)(x))
extern int chosen_checks;
