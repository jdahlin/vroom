// A callee that calls setjmp is not inlined at -O2 (as LLVM's inliner and the
// C walker): in its caller, promotion would keep k in a register, and the
// second return from setjmp would find k as it was before the store
// (cxx-c-suites' memset_promote and 2008-07-13-InlineSetjmp).
#include <setjmp.h>
#include <stdio.h>

static jmp_buf jb;

static void jump()
{
    longjmp(jb, 1);
}

static void set_then_jump(int *x)
{
    if (setjmp(jb))
        return;
    *x = 10;
    jump();
}

int main()
{
    int k = 1;
    set_then_jump(&k);
    printf("%d\n", k);
    return k != 10;
}
