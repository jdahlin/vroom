/* overloadable: an unmarked first declaration keeps its name and heads the set; on equal conversions the
   candidate with enable_if or a pass_object_size parameter wins (glibc's fortify wrappers: open, read, ...) */
#include <stddef.h>

int f(int x) { return 1 + x * 0; }
int f(double x) __attribute__((overloadable));
int f(double x) __attribute__((overloadable)) { return 2 + (int)x * 0; }

int g(const char *p, int flags, ...) { return 10 + *p * 0 + flags * 0; }
int g(const char *p, int flags) __attribute__((overloadable, enable_if(1, "")));
int g(const char *p, int flags) __attribute__((overloadable, enable_if(1, ""))) { return 20 + *p * 0 + flags * 0; }

int h(const char *p, int flags, ...) { return 30 + *p * 0 + flags * 0; }
int h(const char *const p __attribute__((pass_object_size(1))), int flags) __attribute__((overloadable));
int h(const char *const p __attribute__((pass_object_size(1))), int flags) __attribute__((overloadable))
{
    return 40 + *p * 0 + flags * 0;
}

int main(void)
{
    if (f(1) != 1 || f(1.0) != 2)
        return 1;
    if (g("x", 0) != 20)
        return 2;
    if (h("x", 0) != 40)
        return 3;
    return 0;
}
