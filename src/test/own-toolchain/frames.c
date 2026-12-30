//% requires arch=x86_64
//% flags -fexceptions -D_GNU_SOURCE
/* Call frame information no C compiler here writes, and what is found through it: each function
   changes every preserved register, calls back, and says where they are in its own way. */
#include <setjmp.h>
#include <stdint.h>
#include <string.h>
#include <unwind.h>

#define FUNCTION(NAME, ...)                                                   \
    void NAME(void (*callback)(void));                                        \
    __asm__(".text\n.type " #NAME ", @function\n" #NAME ":\n.cfi_startproc\n" \
            __VA_ARGS__ ".cfi_endproc\n.size " #NAME ", . - " #NAME "\n")
#define SPOIL "xor %ebx, %ebx\nxor %ebp, %ebp\nxor %r12d, %r12d\nxor %r13d, %r13d\n"

/* saved with push, no frame pointer; a state remembered and gone back to */
FUNCTION(pushes, "push %rbx\n.cfi_adjust_cfa_offset 8\n.cfi_offset rbx, -16\n"
                 "push %rbp\n.cfi_adjust_cfa_offset 8\n.cfi_offset rbp, -24\n"
                 "push %r12\n.cfi_adjust_cfa_offset 8\n.cfi_offset r12, -32\n"
                 "push %r13\n.cfi_adjust_cfa_offset 8\n.cfi_offset r13, -40\n"
                 "sub $8, %rsp\n.cfi_adjust_cfa_offset 8\n"
                 "test %rdi, %rdi\njne 1f\n.cfi_remember_state\n"
                 "add $8, %rsp\n.cfi_adjust_cfa_offset -8\n"
                 "pop %r13\n.cfi_restore r13\n.cfi_adjust_cfa_offset -8\n"
                 "pop %r12\n.cfi_restore r12\n.cfi_adjust_cfa_offset -8\n"
                 "pop %rbp\n.cfi_restore rbp\n.cfi_adjust_cfa_offset -8\n"
                 "pop %rbx\n.cfi_restore rbx\n.cfi_adjust_cfa_offset -8\n"
                 "ret\n1:\n.cfi_restore_state\n" SPOIL
                 "call *%rdi\nxor %edi, %edi\njmp pushes_end\n"
                 "pushes_end: add $40, %rsp\n.cfi_def_cfa_offset 8\nret\n");

/* the CFA is what is stored at rsp + 8, and the registers are at addresses expressions give:
   DW_CFA_def_cfa_expression {breg7 8; deref}, DW_CFA_expression r {lit N; minus} (the CFA is on
   the stack), rbp's with a loop: 8 is taken from it three times */
FUNCTION(expressions, "lea 8(%rsp), %rax\nsub $56, %rsp\n"
                      "mov %rax, 8(%rsp)\n"
                      "mov %rbx, 40(%rsp)\nmov %rbp, 32(%rsp)\nmov %r12, 24(%rsp)\nmov %r13, 16(%rsp)\n"
                      ".cfi_escape 0x0f, 3, 0x77, 8, 0x06\n"
                      ".cfi_escape 0x10, 3, 2, 0x40, 0x1c\n" /* lit16 */
                      ".cfi_escape 0x10, 3, 2, 0x48, 0x1c\n" /* replaced by the next */
                      ".cfi_escape 0x10, 3, 3, 0x48, 0x1c, 0x96\n"
                      ".cfi_escape 0x10, 6, 14, 0x34, 0x16, 0x38, 0x1c, 0x16, 0x31, 0x1c, 0x12, 0x28, 0xf6, 0xff, "
                      "0x13, 0x96, 0x96\n"
                      ".cfi_escape 0x10, 12, 3, 0x08, 40, 0x1c\n"
                      ".cfi_escape 0x10, 13, 4, 0x09, 0xd0, 0x22, 0x96\n" SPOIL
                      "call *%rdi\nadd $56, %rsp\n.cfi_def_cfa rsp, 8\nret\n");

/* one register in another, one computed: DW_CFA_register, DW_CFA_val_offset, DW_CFA_val_expression */
FUNCTION(moved, "push %rbx\n.cfi_adjust_cfa_offset 8\n.cfi_offset rbx, -16\n"
                "push %r12\n.cfi_adjust_cfa_offset 8\n.cfi_offset r12, -24\n"
                "push %r13\n.cfi_adjust_cfa_offset 8\n.cfi_offset r13, -32\n"
                "sub $16, %rsp\n.cfi_adjust_cfa_offset 16\n"
                "mov %rbp, %rbx\n.cfi_register rbp, rbx\n"
                "xor %ebp, %ebp\n"
                "call *%rdi\nadd $40, %rsp\n.cfi_def_cfa_offset 8\nret\n");

static jmp_buf back;
static struct _Unwind_Exception exception;
static uintptr_t function_wanted;
static uintptr_t seen[4];
static uintptr_t called_cfa;
static const int saved[4] = {3, 6, 12, 13};

static _Unwind_Reason_Code look(struct _Unwind_Context *context, void *unused)
{
    if (_Unwind_GetRegionStart(context) == function_wanted) {
        for (int i = 0; i < 4; i++)
            seen[i] = _Unwind_GetGR(context, saved[i]);
        called_cfa = _Unwind_GetCFA(context);
    }
    return _URC_NO_REASON;
}

static void backtrace_here(void)
{
    _Unwind_Backtrace(look, 0);
}

/* the caller of a function above: its registers have known values at the call, its stack pointer
   is in known_stack */
uintptr_t known_stack;
void known(void (*function)(void (*)(void)), void (*callback)(void));
__asm__(".text\n.type known, @function\nknown:\n.cfi_startproc\n"
        "push %rbx\n.cfi_adjust_cfa_offset 8\n.cfi_offset rbx, -16\n"
        "push %rbp\n.cfi_adjust_cfa_offset 8\n.cfi_offset rbp, -24\n"
        "push %r12\n.cfi_adjust_cfa_offset 8\n.cfi_offset r12, -32\n"
        "push %r13\n.cfi_adjust_cfa_offset 8\n.cfi_offset r13, -40\n"
        "sub $8, %rsp\n.cfi_adjust_cfa_offset 8\n"
        "mov %rdi, %rax\nmov %rsi, %rdi\n"
        "mov $0x1111, %ebx\nmov $0x2222, %ebp\nmov $0x3333, %r12d\nmov $0x4444, %r13d\n"
        "mov %rsp, known_stack(%rip)\n"
        "call *%rax\n"
        "add $8, %rsp\n.cfi_adjust_cfa_offset -8\n"
        "pop %r13\n.cfi_adjust_cfa_offset -8\npop %r12\n.cfi_adjust_cfa_offset -8\n"
        "pop %rbp\n.cfi_adjust_cfa_offset -8\npop %rbx\n.cfi_adjust_cfa_offset -8\n"
        "ret\n.cfi_endproc\n.size known, . - known\n");

/* a landing pad of a function that has pushed four arguments: they are gone there
   (DW_CFA_GNU_args_size, as GCC writes it without a frame pointer) */
void arguments(void (*callback)(void));
void landed(void *exception, uintptr_t difference);
__asm__(".text\n.type arguments, @function\narguments:\n.cfi_startproc\n"
        ".cfi_personality 0x9b, DW.ref.gcc_personality\n.cfi_lsda 0x1b, arguments_table\n"
        "push %rbx\n.cfi_adjust_cfa_offset 8\n.cfi_offset rbx, -16\n"
        "mov %rsp, %rbx\n"
        "push $1\n.cfi_adjust_cfa_offset 8\npush $2\n.cfi_adjust_cfa_offset 8\n"
        "push $3\n.cfi_adjust_cfa_offset 8\npush $4\n.cfi_adjust_cfa_offset 8\n"
        ".cfi_escape 0x2e, 0x20\n"
        "arguments_call: call *%rdi\narguments_return:\n"
        "ud2\n"
        "arguments_pad:\n.cfi_escape 0x2e, 0\n.cfi_def_cfa_offset 16\n"
        "mov %rax, %rdi\nmov %rbx, %rsi\nsub %rsp, %rsi\nand $-16, %rsp\ncall landed\nud2\n"
        ".cfi_endproc\n.size arguments, . - arguments\n"
        ".section .gcc_except_table, \"a\", @progbits\n"
        "arguments_table: .byte 0xff, 0xff, 0x01\n.uleb128 arguments_end - arguments_sites\n"
        "arguments_sites: .uleb128 arguments_call - arguments\n"
        ".uleb128 arguments_return - arguments_call\n"
        ".uleb128 arguments_pad - arguments\n.uleb128 0\narguments_end:\n"
        ".section .data.rel.local, \"aw\", @progbits\n.p2align 3\n"
        "DW.ref.gcc_personality: .quad __gcc_personality_v0\n.text\n");

static uintptr_t landed_difference = 1;
void landed(void *unwinding, uintptr_t difference)
{
    landed_difference = difference;
    _Unwind_Resume(unwinding);
}

static _Unwind_Reason_Code stop(int version, _Unwind_Action actions, _Unwind_Exception_Class class,
                                struct _Unwind_Exception *unwinding, struct _Unwind_Context *context,
                                void *argument)
{
    if (actions & _UA_END_OF_STACK || argument != &back)
        longjmp(back, 1);
    return _URC_NO_REASON;
}

static void force(void)
{
    memset(&exception, 0, sizeof exception);
    _Unwind_ForcedUnwind(&exception, stop, &back);
}

int main(void)
{
    void (*const functions[])(void (*)(void)) = {pushes, expressions, moved};
    const uintptr_t expected[4] = {0x1111, 0x2222, 0x3333, 0x4444};

    function_wanted = (uintptr_t)known;
    for (int i = 0; i < 3; i++) {
        /* (the function may leave them spoiled: back by a jump) */
        memset(seen, 0, sizeof seen);
        if (!setjmp(back)) {
            known(functions[i], backtrace_here);
            longjmp(back, 1);
        }
        /* (a frame's CFA in <unwind.h> is that of the frame it called: its own stack pointer) */
        if (memcmp(seen, expected, sizeof seen) || called_cfa != known_stack)
            return 1 + i;
    }
    if (!setjmp(back))
        arguments(force);
    return landed_difference ? 10 : 0;
}
