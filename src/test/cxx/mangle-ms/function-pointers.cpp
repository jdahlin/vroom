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
// MSVC: ?except@@YAXP6AXXZ@Z
// MSVC: ?except@@YAXP6AXX_E@Z
// MSVC: ?a@@YAXP6AHH@Z@Z
// MSVC: ?b@@YAXP6AXHN@Z@Z
// MSVC: ?c@@YAXA6AHH@Z@Z
// MSVC: ?d@@YAXP6AHH@Z0@Z
// MSVC: ?p@@3P6AHH@ZEA
// MSVC: ?get@@YAP6AHH@ZXZ
// MSVC: ?variadic@@YAXP6AXHZZ@Z
// MSVC: ?inner@@YAXP6AHPEAH0@Z00@Z
// MSVC: ?shared@@YAX_NP6AH00@Z0@Z
// MSVC: ?nested@@YAXP6AHP6AHH@Z@Z@Z
void rvalue(int (&&)(int)) {}
extern int (* const pconst)(int) = nullptr;
int (* volatile pvolatile)(int);
extern int (* const volatile pcv)(int) = nullptr;
// MSVC: ?rvalue@@YAX$$Q6AHH@Z@Z
// MSVC: ?pconst@@3Q6AHH@ZEA
// MSVC: ?pvolatile@@3R6AHH@ZEA
// MSVC: ?pcv@@3S6AHH@ZEA
