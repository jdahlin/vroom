/* operand.h: the x86-64 assembler's structured operand (XOp: register, immediate, memory, or bare
 * expression) and as_x64_insn, the entry that encodes already parsed operands.
 *
 * Two producers share it: the assembler's AT&T text parser (asm.c) and the direct object emitter
 * (arch/x64/codegen/obj.cpp), which builds XOps itself and skips text.  as_x64_insn may modify the
 * mnemonic and the operands in place, so callers pass copies they do not reuse.  It reports errors
 * through as_error_report on the context given. */
#ifndef VCC_X64_OPERAND_H
#define VCC_X64_OPERAND_H
#include "as/as.h"

namespace as
{
enum {
    XrNone,
    XrGpr,
    XrXmm,
    XrSt,
    XrSeg,
    XrRip,
    XrCr,
    XrDr,
    XrZmm,
    XrMask,
    XrMm,
    XrTile /* AMX: tmm0 to tmm7 */
};
enum {
    XkReg,
    XkImm,
    XkMem,
    XkExpr
}; /* XK_EXPR: a bare expression (branch target, absolute memory) */
/* relocation modifiers: sym@MOD */
enum {
    XmNone,
    XmPlt,
    XmGotpcrel,
    XmTpoff,
    XmGottpoff,
    XmTlsgd,
    XmTlsld,
    XmDtpoff,
    XmGotoff,
    XmGot,
    XmImgrel,
    XmSecrel
}; /* (the last two: COFF) */

struct XOp {
    uint8_t kind, cls, reg, size, hi8, star,
        needrex;        /* register: class, number, size; hi8: ah..bh */
    uint8_t mask, zero; /* EVEX destination writemask and zeroing */
    uint8_t broadcast;  /* EVEX embedded broadcast {1toN}: N, or 0 */
    uint8_t written;    /* memory: the bytes of Intel's "size ptr", or 0 */
    int8_t base, index; /* memory: -1 none; base 16: rip */
    uint8_t scale, seg, mod, addr32; /* seg: 0 none, 0x64 fs, 0x65 gs */
    uint8_t
        vsib; /* the index is a vector register of this many bytes (gathers) */
    obj::ElfVal v; /* immediate / displacement / target */
    int hasv;
    bool
        port; /* (%dx), the port of in and out: written as memory, a register */
};

/* Encode already parsed operands using the assembler's instruction families.
 * The mnemonic and operands may be modified; no text parsing is performed. */
int x64_insn(as::Context *a, char *mn, as::XOp *o, int nops);
/* ALU values are the x86 encoding's group digits. */
enum X64Op {
    X64oAdd,
    X64oOr,
    X64oAdc,
    X64oSbb,
    X64oAnd,
    X64oSub,
    X64oXor,
    X64oCmp,
    X64oMov,
    X64oLea,
    X64oMovsx,
    X64oMovzx,
    X64oTest
};
int x64_op(as::Context *a, as::X64Op op, int size, as::XOp *o);
int x64_mov_immediate(as::Context *a, int reg, int size, int64_t value);
/* Branch condition 0..15 is the opcode nibble, 16 is an unconditional jump,
 * and -1 is a direct call. */
int x64_direct_branch(as::Context *a, int condition, uint32_t symbol, int mod);
/* Encode SETcc or CMOVcc with the condition nibble from the compiler record. */
enum X64ConditionOp { X64oSetcc, X64oCmov };
int x64_condition(as::Context *a, as::X64ConditionOp op, int condition,
                  int size, as::XOp *operands);

} // namespace as
#endif
