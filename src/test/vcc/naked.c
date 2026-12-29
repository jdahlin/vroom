/* __attribute__((naked)): the body is the assembly, which finds the stack
   pointer and the arguments as the caller left them */
#ifdef __wasm__
/* (WebAssembly has neither the pointer nor registers) */
int main(void) { return 0; }
#else
#if defined(__x86_64__)
#define ADD "leal (%rdi,%rsi), %eax\n\tretq"
#define LOAD "movl (%rdi), %eax\n\tretq"
#define EIGHTH "movl 16(%rsp), %eax\n\tretq"
#define SAVED "pushq %%rbx\n\tmovl %%edi, %%ebx\n\tmovl %%ebx, %%eax\n\tpopq %%rbx\n\tretq"
#define CLOBBERS "rbx"
#else
#define ADD "add w0, w0, w1\n\tret"
#define LOAD "ldr w0, [x0]\n\tret"
#define EIGHTH "mov w0, w7\n\tret"
#define SAVED "str x19, [sp, #-16]!\n\tmov w19, w0\n\tmov w0, w19\n\tldr x19, [sp], #16\n\tret"
#define CLOBBERS "x19"
#endif

__attribute__((naked)) int add(int a, int b) { __asm__(ADD); }
__attribute__((naked)) static int load(const int *p) { __asm__ volatile(LOAD); }
/* (x86-64: the second one on the stack, behind the return address) */
__attribute__((naked)) int eighth(int a, int b, int c, int d, int e, int f, int g, int h) { __asm__(EIGHTH); }
/* the clobbered register is the assembly's to save */
__attribute__((naked)) int saved(int a) { __asm__(SAVED ::: CLOBBERS); }

int main(void)
{
    int five = 5;
    if (add(2, 3) != 5 || load(&five) != 5)
        return 1;
    if (eighth(1, 2, 3, 4, 5, 6, 7, 8) != 8)
        return 2;
    return saved(7) != 7;
}
#endif
