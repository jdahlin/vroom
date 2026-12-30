/* [ext:gnu_attributes] naked: the body is the assembly, which finds the
   stack pointer and the arguments as the caller left them */
#ifdef __wasm__
/* (WebAssembly has neither the pointer nor registers) */
int main() { return 0; }
#else
#if defined(_WIN64) && defined(__x86_64__)
#define ADD "leal (%rcx,%rdx), %eax\n\tretq"
#define LOAD "movl (%rcx), %eax\n\tretq"
#define EIGHTH "movl 64(%rsp), %eax\n\tretq"
#define SAVED "pushq %%rbx\n\tmovl %%ecx, %%ebx\n\tmovl %%ebx, %%eax\n\tpopq %%rbx\n\tretq"
#define SECOND "movl %edx, %eax\n\tretq"
#define CLOBBERS "rbx"
#elif defined(__x86_64__)
#define SECOND "movl %esi, %eax\n\tretq"
#define ADD "leal (%rdi,%rsi), %eax\n\tretq"
#define LOAD "movl (%rdi), %eax\n\tretq"
#define EIGHTH "movl 16(%rsp), %eax\n\tretq"
#define SAVED "pushq %%rbx\n\tmovl %%edi, %%ebx\n\tmovl %%ebx, %%eax\n\tpopq %%rbx\n\tretq"
#define CLOBBERS "rbx"
#else
#define SECOND "mov w0, w1\n\tret"
#define ADD "add w0, w0, w1\n\tret"
#define LOAD "ldr w0, [x0]\n\tret"
#define EIGHTH "mov w0, w7\n\tret"
#define SAVED "str x19, [sp, #-16]!\n\tmov w19, w0\n\tmov w0, w19\n\tldr x19, [sp], #16\n\tret"
#define CLOBBERS "x19"
#endif

__attribute__((naked)) int add(int, int) { asm(ADD); }
template <typename T>
__attribute__((naked)) T eighth(T, T, T, T, T, T, T, T) { asm(EIGHTH); }
struct Base {
    int value;
    [[gnu::naked]] int get() const { asm volatile(LOAD); }
};
struct Shape {
    virtual int sides(int) = 0;
};
struct Square : Shape {
    int sides(int) override;
};
/* (the key function: the virtual table comes with it) */
__attribute__((naked)) int Square::sides(int) { asm(SECOND); }
__attribute__((naked)) int saved(int) { asm(SAVED ::: CLOBBERS); }

int main()
{
    Base five{5};
    Square square;
    Shape &shape = square;
    if (add(2, 3) != 5 || five.get() != 5)
        return 1;
    if (eighth(1, 2, 3, 4, 5, 6, 7, 8) != 8)
        return 2;
    if (shape.sides(4) != 4)
        return 3;
    return saved(7) != 7;
}
#endif
