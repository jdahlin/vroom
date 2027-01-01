/* a name of the C library that nothing declares: the header that does, as in C */
/* diag-vxx-flags: -std=c++20 */
int a() { return puts("x"); }
uint32_t b;
unsigned long c(const char *s) { return strlen(s); }
int d = INT_MAX;
int e() { return nowhere_at_all; }
