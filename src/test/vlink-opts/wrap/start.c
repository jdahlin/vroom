int foo(void); extern int weakly(void) __attribute__((weak));
int data; void _start(void) { data = foo(); }
