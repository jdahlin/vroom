/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: -O0: clang emits the exception table and personality of a function-try-block that vcc omits at -O0 (also -fvir-cxx=off) */
// A function-local static in a function-try-block's handler and in a GNU
// statement expression is defined with its initializer (no C body to
// find it in)
__attribute__((noinline)) void thrower() { throw 1; }
int f() try { thrower(); return 0; } catch (...) { static int x = 7; return x; }
int g() { return ({ static int x = 8; x; }); }
int h(int n) { return n + ({ static int y = 9; y; }) + (0, ({ static int z = 10; z; })); }

int main() { return f() + g() + h(1) == 7 + 8 + 20 ? 0 : 1; }
