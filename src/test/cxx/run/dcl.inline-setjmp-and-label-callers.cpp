// Callees VIR's inliner must leave as calls: one that calls setjmp (its
// locals are not the caller's, which a longjmp finds as they were), and one
// whose static table holds a label's address.
#include <setjmp.h>

static jmp_buf jb;
static void jump() { longjmp(jb, 1); }
static void set(int *x)
{
    if (setjmp(jb))
        return;
    *x = 10;
    jump();
}

void *__attribute__((noinline)) first(void **table) { return *table; }
static inline int labelled()
{
    static void *table[] = {&&here};
    first(table);
here:
    return 17;
}
__attribute__((noinline)) int use() { return labelled(); }

int main()
{
    int a = 1;
    set(&a);
    if (a != 10)
        return 1;
    return use() != 17;
}
