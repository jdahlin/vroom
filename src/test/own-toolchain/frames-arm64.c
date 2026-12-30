//% requires arch=aarch64
//% flags -fexceptions -D_GNU_SOURCE
/* frames.c for arm64 (DWARF for the Arm 64-bit Architecture): each function changes preserved
   registers, calls back, and says where they are in its own way.  Register 30 is the return
   address, 72 is d8. */
#include <setjmp.h>
#include <stdint.h>
#include <string.h>
#include <unwind.h>

#define FUNCTION(NAME, ...)                                                   \
    void NAME(void (*callback)(void));                                        \
    __asm__(".text\n.type " #NAME ", %function\n" #NAME ":\n.cfi_startproc\n" \
            __VA_ARGS__ ".cfi_endproc\n.size " #NAME ", . - " #NAME "\n")
#define SPOIL "mov x19, #0\nmov x20, #0\nmov x21, #0\nmov x22, #0\nfmov d8, xzr\n"
#define SAVE \
    "stp x29, x30, [sp, #-64]!\n.cfi_def_cfa_offset 64\n.cfi_offset 29, -64\n.cfi_offset 30, -56\n" \
    "stp x19, x20, [sp, #16]\n.cfi_offset 19, -48\n.cfi_offset 20, -40\n"                          \
    "stp x21, x22, [sp, #32]\n.cfi_offset 21, -32\n.cfi_offset 22, -24\n"                          \
    "str d8, [sp, #48]\n.cfi_offset 72, -16\n"
#define RESTORE                                                                                  \
    "ldr d8, [sp, #48]\n.cfi_restore 72\nldp x21, x22, [sp, #32]\n.cfi_restore 21\n"             \
    ".cfi_restore 22\nldp x19, x20, [sp, #16]\n.cfi_restore 19\n.cfi_restore 20\n"               \
    "ldp x29, x30, [sp], #64\n.cfi_restore 29\n.cfi_restore 30\n.cfi_def_cfa_offset 0\n"

/* stored in the frame; a state remembered and gone back to */
FUNCTION(stored, SAVE "cbnz x0, 1f\n.cfi_remember_state\n" RESTORE "ret\n"
                      "1:\n.cfi_restore_state\n" SPOIL "blr x0\n" RESTORE "ret\n");

/* the return address signed with either key, the CFA the modifier: the frame says so with
   DW_CFA_AARCH64_negate_ra_state, the second key with a B in its augmentation */
FUNCTION(signed_a, "hint #25\n.cfi_negate_ra_state\n" SAVE SPOIL "blr x0\n" RESTORE
                   "hint #29\n.cfi_negate_ra_state\nret\n");
FUNCTION(signed_b, ".cfi_b_key_frame\nhint #27\n.cfi_negate_ra_state\n" SAVE SPOIL "blr x0\n" RESTORE
                   "hint #31\n.cfi_negate_ra_state\nret\n");

/* the CFA is what is stored at sp + 8, and the registers are at addresses expressions give:
   DW_CFA_def_cfa_expression {breg31 8; deref}, DW_CFA_expression r {lit N; minus} (the CFA is on
   the stack), x20's with a loop: 8 is taken from it four times */
FUNCTION(expressions, "mov x9, sp\nsub sp, sp, #80\nstr x9, [sp, #8]\n"
                      "str d8, [sp, #64]\nstp x20, x19, [sp, #48]\nstp x22, x21, [sp, #32]\n"
                      "stp x30, x29, [sp, #16]\n"
                      ".cfi_escape 0x0f, 3, 0x8f, 8, 0x06\n"
                      ".cfi_escape 0x10, 72, 2, 0x40, 0x1c\n" /* lit16 */
                      ".cfi_escape 0x10, 19, 2, 0x40, 0x1c\n" /* replaced by the next */
                      ".cfi_escape 0x10, 19, 3, 0x48, 0x1c, 0x96\n"
                      ".cfi_escape 0x10, 20, 14, 0x34, 0x16, 0x38, 0x1c, 0x16, 0x31, 0x1c, 0x12, 0x28, 0xf6, 0xff, "
                      "0x13, 0x96, 0x96\n"
                      ".cfi_escape 0x10, 21, 3, 0x08, 40, 0x1c\n"
                      ".cfi_escape 0x10, 22, 4, 0x09, 0xd0, 0x22, 0x96\n"
                      ".cfi_escape 0x10, 29, 3, 0x08, 56, 0x1c\n"
                      ".cfi_escape 0x10, 30, 3, 0x08, 64, 0x1c\n" SPOIL "blr x0\n"
                      "ldr x30, [sp, #16]\nadd sp, sp, #80\n.cfi_def_cfa sp, 0\n.cfi_same_value 30\nret\n");

/* one register and the return address in others, one computed: DW_CFA_register,
   DW_CFA_val_expression {const2u 0x2222} */
FUNCTION(moved, "mov x23, x19\n.cfi_register 19, 23\nmov x24, x30\n.cfi_register 30, 24\n"
                ".cfi_escape 0x16, 20, 3, 0x0a, 0x22, 0x22\n"
                "mov x19, #0\nmov x20, #0\nblr x0\nmov x30, x24\n.cfi_same_value 30\nret\n");

static jmp_buf back;
static uintptr_t function_wanted;
static uintptr_t seen[5];
static uintptr_t called_cfa;
static const int saved[5] = {19, 20, 21, 22, 72};

static _Unwind_Reason_Code look(struct _Unwind_Context *context, void *unused)
{
    if (_Unwind_GetRegionStart(context) == function_wanted) {
        for (int i = 0; i < 5; i++)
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
__asm__(".text\n.type known, %function\nknown:\n.cfi_startproc\n" SAVE
        "mov x9, x0\nmov x0, x1\n"
        "mov x19, #0x1111\nmov x20, #0x2222\nmov x21, #0x3333\nmov x22, #0x4444\n"
        "mov x10, #0x5555\nfmov d8, x10\n"
        "adrp x10, known_stack\nmov x11, sp\nstr x11, [x10, :lo12:known_stack]\n"
        "blr x9\n" RESTORE "ret\n.cfi_endproc\n.size known, . - known\n");

int main(void)
{
    void (*const functions[])(void (*)(void)) = {stored, signed_a, signed_b, expressions, moved};
    const uintptr_t expected[5] = {0x1111, 0x2222, 0x3333, 0x4444, 0x5555};

    function_wanted = (uintptr_t)known;
    for (int i = 0; i < 5; i++) {
        /* (the function may leave them spoiled: back by a jump) */
        memset(seen, 0, sizeof seen);
        if (!setjmp(back)) {
            known(functions[i], backtrace_here);
            longjmp(back, 1);
        }
        if (memcmp(seen, expected, sizeof seen) || called_cfa != known_stack)
            return 1 + i;
    }
    return 0;
}
