void a(int (*f)(int)) {}
void b(void (*f)(int, double)) {}
void c(int (&f)(int)) {}
void d(int (*f)(int), int (*g)(int)) {}
int (*p)(int);
int (*get())(int) { return p; }
void variadic(void (*f)(int, ...)) {}
void inner(int (*f)(int*, int*), int*, int*) {}
void shared(bool, int (*f)(bool, bool), bool) {}
void nested(int (*f)(int (*)(int))) {}
void except(void (*)()) {}
void except(void (*)() noexcept) {}
// MANGLE: ?except@@YAXP6AXXZ@Z
// MANGLE: ?except@@YAXP6AXX_E@Z
// MANGLE: ?a@@YAXP6AHH@Z@Z
// MANGLE: ?b@@YAXP6AXHN@Z@Z
// MANGLE: ?c@@YAXA6AHH@Z@Z
// MANGLE: ?d@@YAXP6AHH@Z0@Z
// MANGLE: ?p@@3P6AHH@ZEA
// MANGLE: ?get@@YAP6AHH@ZXZ
// MANGLE: ?variadic@@YAXP6AXHZZ@Z
// MANGLE: ?inner@@YAXP6AHPEAH0@Z00@Z
// MANGLE: ?shared@@YAX_NP6AH00@Z0@Z
// MANGLE: ?nested@@YAXP6AHP6AHH@Z@Z@Z
void rvalue(int (&&)(int)) {}
extern int (* const pconst)(int) = nullptr;
int (* volatile pvolatile)(int);
extern int (* const volatile pcv)(int) = nullptr;
// MANGLE: ?rvalue@@YAX$$Q6AHH@Z@Z
// MANGLE: ?pconst@@3Q6AHH@ZEA
// MANGLE: ?pvolatile@@3R6AHH@ZEA
// MANGLE: ?pcv@@3S6AHH@ZEA
