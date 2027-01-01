/* a const volatile variable is no constant: a condition of it goes both ways */
/* diag-flags: -Wsometimes-uninitialized */
static const volatile int stop = 0, go = 1;
int a(void) { while (!stop) { } }
int b(void) { if (go) return 1; }
_Noreturn void c(void) { while (go) { } }
int d(void) { int x; if (go) x = 1; return x; }
