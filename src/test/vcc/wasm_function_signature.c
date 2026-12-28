/* vcc-requires: os=emscripten */
/* vcc-flags: -mgc -mreference-types */
/* __builtin_wasm_test_function_pointer_signature: whether the function is of
   the type the pointer points to.  CPython calls a function given with too
   few parameters so (Python/emscripten_trampoline_inner.c). */
struct pair {
    long long a, b;
};
typedef int (*binary)(int, double);
typedef void (*action)(void);
typedef struct pair (*maker)(char *);
typedef float (*unary)(int);

static int add(int a, double b)
{
    return a + (int)b;
}
static void nothing(void)
{
}
static struct pair make(char *p)
{
    struct pair made = {p != 0, 2};
    return made;
}

__attribute__((noinline)) static int kind(void *function)
{
    int bits = 0;
    if (__builtin_wasm_test_function_pointer_signature((binary)function))
        bits |= 1;
    if (__builtin_wasm_test_function_pointer_signature((action)function))
        bits |= 2;
    bits |= __builtin_wasm_test_function_pointer_signature((maker)function)
            << 2;
    if (__builtin_wasm_test_function_pointer_signature((unary)function))
        bits |= 8;
    return bits;
}

int main(void)
{
    if (kind((void *)add) != 1)
        return 1;
    if (kind((void *)nothing) != 2)
        return 2;
    if (kind((void *)make) != 4)
        return 3;
    return 0;
}
