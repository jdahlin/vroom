//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* cxx-run-flags: -std=c++20 */
/* sema2: GNU __null, a null pointer constant of the
   pointer's width: long, or Windows's long long */
struct M { long a; void *q; } m = { 0, __null };
int pick(int *) { return 1; }
int pick(__PTRDIFF_TYPE__) { return 2; }
static_assert(sizeof(__null) == sizeof(void *));
static_assert(__is_same(decltype(__null), __PTRDIFF_TYPE__));
int main() { int *p = __null; return !(p == __null && m.q == nullptr && pick(__null) == 2 && pick(p) == 1); }
