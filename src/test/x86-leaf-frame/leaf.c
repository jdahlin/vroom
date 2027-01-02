#define NI __attribute__((noinline))
NI int fl_literal(void) { return 151; }
NI void fl_empty(void) {}
struct fl_interrupt_frame { unsigned long ip, cs, flags, sp, ss; };
__attribute__((interrupt)) void fl_interrupt(struct fl_interrupt_frame *frame) { (void)frame; }
NI int fl_other_literal(void) { return 152; }
NI void *fl_frame(void) { return __builtin_frame_address(0); }
NI void *fl_return(void) { return __builtin_return_address(0); }
NI void fl_raw(void) { __asm__ volatile("nop"); }
NI int fl_parameter(int x) { return x + 1; }
NI int fl_stack(int a,int b,int c,int d,int e,int f,int g) { return g; }
NI int fl_aligned(void)
{
    volatile unsigned char a[64] __attribute__((aligned(64)));
    a[0] = 7;
    return a[0];
}
NI int fl_callee(void) { return 11; }
/* Keep work after the call so sibling-call lowering cannot remove it. */
NI int fl_call(void) { return fl_callee() + 1; }
static __INTPTR_TYPE__ fl_env[5];
NI int fl_setjmp(void) { return __builtin_setjmp(fl_env); }
NI int fl_alloca(void)
{
    /* (a size that is known would be a local's) */
    volatile int size = 16;
    volatile int *p = __builtin_alloca(size);
    *p = 19;
    return *p;
}
NI int fl_clobber(void) { __asm__ volatile("" : : : "rbx"); return 23; }
int main(void)
{
    fl_empty();
    if (fl_literal() != 151 || fl_other_literal() != 152) return 1;
    if (!fl_frame() || !fl_return()) return 2;
    fl_raw();
    if (fl_parameter(5) != 6 || fl_stack(1,2,3,4,5,6,7) != 7) return 3;
    if (fl_aligned() != 7 || fl_call() != 12 || fl_setjmp() != 0) return 4;
    if (fl_alloca() != 19 || fl_clobber() != 23) return 5;
    return 0;
}
