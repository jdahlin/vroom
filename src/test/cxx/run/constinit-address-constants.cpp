/* [dcl.constinit]/2: a constinit variable whose initializer is an address
   constant (a function, a string literal, an object) has constant
   initialization: libc++abi's cxa_default_handlers.cpp declares
   `static constinit const char* cause = "uncaught";` and a handler
   pointer initialized with a function. */
extern "C" int printf(const char *, ...);

typedef void (*handler)();
static int calls;
static void first() { calls += 1; }
static void second() { calls += 10; }
static int object = 5;

static constinit const char *cause = "uncaught";
constinit handler current = first;
constinit handler none = nullptr;
constinit int *where = &object;
constinit const char *fixed = "fixed";

int main()
{
    current();
    current = second;
    current();
    *where += 1;
    printf("%s %s %d %d %d\n", cause, fixed, calls, object, none == nullptr);
    return 0;
}
