/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: GNU __null, a null pointer constant of type long */
struct M { long a; void *q; } m = { 0, __null };
int pick(int *) { return 1; }
int pick(long) { return 2; }
static_assert(sizeof(__null) == sizeof(void *));
static_assert(__is_same(decltype(__null), long));
int main() { int *p = __null; return !(p == __null && m.q == nullptr && pick(__null) == 2 && pick(p) == 1); }
