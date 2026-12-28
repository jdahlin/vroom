extern int own_data; int own_fn(int); __attribute__((weak)) int missing(void); extern int nowhere;
int f(void) { return own_fn(own_data) + (missing ? missing() : 0) + nowhere; } int *g(void) { return &own_data; } int (*h(void))(int) { return own_fn; } int *tab[] = {&own_data, &own_data + 2}; int (*ft[])(int) = {own_fn};
int *plain = &nowhere;
int own2(void) { return 2; } int *gp(void) { return (int *)&tab; }
