/* A callee-saved register is saved when an instruction writes it.  The allocator gives one to a
 * value that is then folded into its reader's address or operand, and nothing writes it: the save,
 * the restore and the frame for them stood in a leaf (arch/x64/codegen/lower.cpp,
 * x64_allocated_registers_save).  An asm keeps the save of what it clobbers without naming it.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * NO-TEXT: add: %rbx
 * NO-TEXT: add: %rsp
 * TEXT: across_call: pushq\t%rbx
 * TEXT: across_call: popq\t%rbx
 * TEXT: clobbered: pushq\t%rbx
 * TEXT: result: pushq\t%rbx
 */
void g(void);
void add(unsigned char *p, int n, unsigned char a)
{
    for (int i = 0; i < n; i++)
        p[i] += a;
}
int across_call(int x) { g(); return x; }
void clobbered(void) { __asm__ volatile("cpuid" : : : "rax", "rbx", "rcx", "rdx"); }
int result(void)
{
    int b;
    __asm__ volatile("cpuid" : "=b"(b) : : "rax", "rcx", "rdx");
    return b;
}
