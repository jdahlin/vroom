#ifndef VCC_A64_H
#define VCC_A64_H
/*
 * A64 instruction encoder.
 *
 * Two layers:
 *  - inline encoders for the common instruction classes, for the
 *    emitter (pure functions, no state, no allocation);
 *  - a64_asm(): the assembler's entry point, a mnemonic table over parsed
 *    operands (A64Op), producing one instruction word and at most one
 *    fixup (an R_AARCH64_* type and a symbolic value for elf_fixup()).
 *
 * Everything here is reentrant; the tables are const.
 */
#include <stddef.h>
#include <stdint.h>
#include "obj/obj.h"

/* ---- registers ---- */
inline constexpr int A64X = 0, A64W = 1, A64V = 2, A64Q = 3, A64D = 4, A64S = 5,
                     A64H = 6, A64B = 7, A64Z = 8,
                     A64P = 9;     /* A64Op.cls (Z/P: SVE) */
inline constexpr auto A64_ZR = 31; /* xzr/wzr (A64Op.sp == 0) */
inline constexpr auto A64_SP = 31; /* sp/wsp  (A64Op.sp == 1) */

/* vector arrangements (A64Op.arr): size + Q */
inline constexpr int
    A64ArrNone = 0,
    A648b = 1, A6416b = 2, A644h = 3, A648h = 4, A642s = 5, A644s = 6,
    A641d = 7, A642d = 8, A641q = 9, A64Elb = 10, A64Elh = 11, A64Els = 12,
    A64Eld = 13, A64Elq = 14, /* element only: .b .h .s .d .q */
    A64El4b = 15,
    A64El2h =
        16; /* four bytes or two halfwords as an element; .2h also a quarter of a register */

/* shifts / extends (A64Op.shift) */
inline constexpr int A64Lsl = 0, A64Lsr = 1, A64Asr = 2, A64Ror = 3, A64Msl = 4,
                     A64Uxtb = 5, A64Uxth = 6, A64Uxtw = 7, A64Uxtx = 8,
                     A64Sxtb = 9, A64Sxth = 10, A64Sxtw = 11, A64Sxtx = 12,
                     A64Mul = 13; /* SVE: mul #imm */

/* condition codes */
inline constexpr int A64Eq = 0, A64Ne = 1, A64Hs = 2, A64Lo = 3, A64Mi = 4,
                     A64Pl = 5, A64Vs = 6, A64Vc = 7, A64Hi = 8, A64Ls = 9,
                     A64Ge = 10, A64Lt = 11, A64Gt = 12, A64Le = 13, A64Al = 14,
                     A64Nv = 15;

/* relocation-operator modifiers (A64Op.mod) */
inline constexpr int
    A64ModNone = 0,
    A64ModLo12 = 1, A64ModPgHi21 = 2, A64ModPgHi21Nc = 3, A64ModAbsG0 = 4,
    A64ModAbsG0Nc = 5, A64ModAbsG1 = 6, A64ModAbsG1Nc = 7, A64ModAbsG2 = 8,
    A64ModAbsG2Nc = 9, A64ModAbsG3 = 10, A64ModGot = 11, A64ModGotLo12 = 12,
    A64ModAbsG0S = 13, A64ModAbsG1S = 14, A64ModAbsG2S = 15,
    /* TLS and pc-relative operators */
    A64ModTlsdesc = 16, A64ModTlsdescLo12 = 17, A64ModGottprel = 18,
    A64ModGottprelLo12Nc = 19, A64ModGottprelG1 = 20, A64ModGottprelG0Nc = 21,
    A64ModTprelG2 = 22, A64ModTprelG1 = 23, A64ModTprelG1Nc = 24,
    A64ModTprelG0 = 25, A64ModTprelG0Nc = 26, A64ModTprelHi12 = 27,
    A64ModTprelLo12 = 28, A64ModTprelLo12Nc = 29, A64ModDtprelG2 = 30,
    A64ModDtprelG1 = 31, A64ModDtprelG1Nc = 32, A64ModDtprelG0 = 33,
    A64ModDtprelG0Nc = 34, A64ModDtprelHi12 = 35, A64ModDtprelLo12 = 36,
    A64ModDtprelLo12Nc = 37, A64ModPrelG3 = 38, A64ModPrelG2 = 39,
    A64ModPrelG2Nc = 40, A64ModPrelG1 = 41, A64ModPrelG1Nc = 42,
    A64ModPrelG0 = 43, A64ModPrelG0Nc = 44,
    /* Mach-O x@TLVPPAGE / x@TLVPPAGEOFF (macho_dialect_translate spells them :vcc_tlvp:) */
    A64ModTlvp = 45, A64ModTlvpLo12 = 46, A64ModCount = 47;

/* ---- parsed operand ---- */
inline constexpr int A64oNone = 0, A64oReg = 1, A64oVreg = 2, A64oVelem = 3,
                     A64oList = 4, A64oImm = 5, A64oMem = 6, A64oShift = 7,
                     A64oCond = 8, A64oName = 9, A64oFimm = 10;
inline constexpr int A64mOff = 0, A64mPre = 1, A64mPost = 2,
                     A64mReg = 3; /* A64Op.mode */

namespace as
{

struct A64Op {
    uint8_t kind;
    uint8_t cls;   /* REG/VREG/VELEM/LIST: register class */
    uint8_t reg;   /* register number; MEM: base */
    uint8_t sp;    /* REG: written as sp/wsp; MEM: unused */
    uint8_t arr;   /* VREG/VELEM/LIST arrangement */
    uint8_t nregs; /* LIST: count */
    uint8_t idx;   /* VELEM/LIST: element index */
    uint8_t hasidx;
    uint8_t shift;    /* SHIFT: kind; MEM REG mode: extend kind */
    uint8_t hasamt;   /* SHIFT/MEM: an explicit #amount was given */
    uint8_t mode;     /* MEM: A64M_* */
    uint8_t index;    /* MEM REG mode: index register */
    uint8_t idxcls;   /* MEM REG mode: A64_X / A64_W */
    uint8_t mod;      /* IMM/MEM offset: A64_MOD_* */
    uint8_t hassym;   /* IMM/MEM offset: v has symbols (not a constant) */
    uint8_t hash;     /* IMM: written with '#' */
    uint8_t wb;       /* REG: followed by '!' (MOPS) */
    uint8_t mulvl;    /* MEM: offset followed by ', mul vl' (SVE) */
    uint8_t pq;       /* REG P: /z = 1, /m = 2 (SVE predication) */
    int64_t imm;      /* IMM value, MEM offset, SHIFT amount */
    double fimm;      /* FIMM */
    obj::ElfVal v;    /* symbolic part (v.c holds the constant part) */
    const char *name; /* NAME / COND spelling */
    uint32_t nlen;
};

struct A64Fix {
    uint32_t type;
    obj::ElfVal v;
}; /* type 0 = no fixup */

/* SVE predicate pattern (pow2, vl1 ... all) -> its number, else -1 */
int sve_pattern(const char *s, size_t n);

/* Assemble one instruction.  Returns 0 and sets *out (and *fix) or returns
 * -1 with *err pointing at a static message. */
int a64_asm(const char *mn, size_t mnlen, const A64Op *op, int nop,
            uint32_t *out, A64Fix *fix, const char **err);

/* System register / PSTATE / operation-name lookups (generated tables). */
int a64_sysreg(const char *name, size_t len,
               int write); /* op0:op1:CRn:CRm:op2 (16 bits) or -1 */
int a64_cond(const char *s, size_t len); /* -1 if not a condition */

/* Logical (bitmask) immediate: N:immr:imms (13 bits) or -1. */
int a64_logimm(uint64_t imm, int is64);

/* ---- inline encoders for the emitter ---- */
constexpr uint32_t a64_movz(int sf, unsigned rd, unsigned imm16, unsigned hw)
{
    return 0x52800000u | static_cast<uint32_t>(sf) << 31 | hw << 21 |
           (imm16 & 0xffff) << 5 | rd;
}
constexpr uint32_t a64_movn(int sf, unsigned rd, unsigned imm16, unsigned hw)
{
    return 0x12800000u | static_cast<uint32_t>(sf) << 31 | hw << 21 |
           (imm16 & 0xffff) << 5 | rd;
}
constexpr uint32_t a64_movk(int sf, unsigned rd, unsigned imm16, unsigned hw)
{
    return 0x72800000u | static_cast<uint32_t>(sf) << 31 | hw << 21 |
           (imm16 & 0xffff) << 5 | rd;
}
/* add/sub (immediate): op 0 add 1 sub, s sets flags; rn/rd 31 = sp (rd: zr if s) */
constexpr uint32_t a64_addsub_imm(int sf, int op, int s, unsigned rd,
                                  unsigned rn, unsigned imm12, int lsl12)
{
    return 0x11000000u | static_cast<uint32_t>(sf) << 31 |
           static_cast<uint32_t>(op) << 30 | static_cast<uint32_t>(s) << 29 |
           static_cast<uint32_t>(lsl12) << 22 | (imm12 & 0xfff) << 10 |
           rn << 5 | rd;
}
/* add/sub (shifted register) */
constexpr uint32_t a64_addsub_reg(int sf, int op, int s, unsigned rd,
                                  unsigned rn, unsigned rm, unsigned shift,
                                  unsigned amt)
{
    return 0x0b000000u | static_cast<uint32_t>(sf) << 31 |
           static_cast<uint32_t>(op) << 30 | static_cast<uint32_t>(s) << 29 |
           shift << 22 | rm << 16 | (amt & 63) << 10 | rn << 5 | rd;
}
/* logical (shifted register): opc 0 and 1 orr 2 eor 3 ands; n inverts rm */
constexpr uint32_t a64_logic_reg(int sf, unsigned opc, int n, unsigned rd,
                                 unsigned rn, unsigned rm, unsigned shift,
                                 unsigned amt)
{
    return 0x0a000000u | static_cast<uint32_t>(sf) << 31 | opc << 29 |
           shift << 22 | static_cast<uint32_t>(n) << 21 | rm << 16 |
           (amt & 63) << 10 | rn << 5 | rd;
}
/* logical (immediate): nimms from a64_logimm() */
constexpr uint32_t a64_logic_imm(int sf, unsigned opc, unsigned rd, unsigned rn,
                                 unsigned nimms)
{
    return 0x12000000u | static_cast<uint32_t>(sf) << 31 | opc << 29 |
           nimms << 10 | rn << 5 | rd;
}
/* bitfield: opc 0 sbfm 1 bfm 2 ubfm */
constexpr uint32_t a64_bfm(int sf, unsigned opc, unsigned rd, unsigned rn,
                           unsigned immr, unsigned imms)
{
    return 0x13000000u | static_cast<uint32_t>(sf) << 31 | opc << 29 |
           static_cast<uint32_t>(sf) << 22 | immr << 16 | imms << 10 | rn << 5 |
           rd;
}
/* data processing 3-source: madd (o0=0) / msub (o0=1) */
constexpr uint32_t a64_madd(int sf, int o0, unsigned rd, unsigned rn,
                            unsigned rm, unsigned ra)
{
    return 0x1b000000u | static_cast<uint32_t>(sf) << 31 | rm << 16 |
           static_cast<uint32_t>(o0) << 15 | ra << 10 | rn << 5 | rd;
}
/* data processing 2-source: opcode 2 udiv 3 sdiv 8 lslv 9 lsrv 10 asrv 11 rorv */
constexpr uint32_t a64_dp2(int sf, unsigned opcode, unsigned rd, unsigned rn,
                           unsigned rm)
{
    return 0x1ac00000u | static_cast<uint32_t>(sf) << 31 | rm << 16 |
           opcode << 10 | rn << 5 | rd;
}
/* conditional select: op/o2 0,0 csel 0,1 csinc 1,0 csinv 1,1 csneg */
constexpr uint32_t a64_csel(int sf, int op, int o2, unsigned rd, unsigned rn,
                            unsigned rm, unsigned cond)
{
    return 0x1a800000u | static_cast<uint32_t>(sf) << 31 |
           static_cast<uint32_t>(op) << 30 | rm << 16 | cond << 12 |
           static_cast<uint32_t>(o2) << 10 | rn << 5 | rd;
}
/* load/store unsigned offset: size 0..3, opc 0 str 1 ldr 2 ldrs(64) 3 ldrs(32); v = SIMD&FP */
constexpr uint32_t a64_ldst_uoff(unsigned size, int v, unsigned opc,
                                 unsigned rt, unsigned rn, unsigned uimm12)
{
    return 0x39000000u | size << 30 | static_cast<uint32_t>(v) << 26 |
           opc << 22 | (uimm12 & 0xfff) << 10 | rn << 5 | rt;
}
/* load/store unscaled / pre / post: idx 0 unscaled(ldur) 1 post 3 pre */
constexpr uint32_t a64_ldst_imm9(unsigned size, int v, unsigned opc,
                                 unsigned idx, unsigned rt, unsigned rn,
                                 int simm9)
{
    return 0x38000000u | size << 30 | static_cast<uint32_t>(v) << 26 |
           opc << 22 | (static_cast<uint32_t>(simm9) & 0x1ff) << 12 |
           idx << 10 | rn << 5 | rt;
}
/* load/store pair: opc 0 32-bit 2 64-bit; mode 1 post 2 offset 3 pre; l load */
constexpr uint32_t a64_ldstp(unsigned opc, int v, unsigned mode, int l,
                             unsigned rt, unsigned rt2, unsigned rn, int simm7)
{
    return 0x28000000u | opc << 30 | static_cast<uint32_t>(v) << 26 |
           mode << 23 | static_cast<uint32_t>(l) << 22 |
           (static_cast<uint32_t>(simm7) & 0x7f) << 15 | rt2 << 10 | rn << 5 |
           rt;
}
constexpr uint32_t a64_b(int64_t off)
{
    return 0x14000000u | (static_cast<uint32_t>(off >> 2) & 0x3ffffff);
}
constexpr uint32_t a64_bl(int64_t off)
{
    return 0x94000000u | (static_cast<uint32_t>(off >> 2) & 0x3ffffff);
}
constexpr uint32_t a64_bcond(unsigned cond, int64_t off)
{
    return 0x54000000u | (static_cast<uint32_t>(off >> 2) & 0x7ffff) << 5 |
           cond;
}
constexpr uint32_t a64_cbz(int sf, int nz, unsigned rt, int64_t off)
{
    return 0x34000000u | static_cast<uint32_t>(sf) << 31 |
           static_cast<uint32_t>(nz) << 24 |
           (static_cast<uint32_t>(off >> 2) & 0x7ffff) << 5 | rt;
}
constexpr uint32_t a64_tbz(int nz, unsigned rt, unsigned bit, int64_t off)
{
    return 0x36000000u | (bit >> 5) << 31 | static_cast<uint32_t>(nz) << 24 |
           (bit & 31) << 19 | (static_cast<uint32_t>(off >> 2) & 0x3fff) << 5 |
           rt;
}
constexpr uint32_t a64_br(unsigned rn)
{
    return 0xd61f0000u | rn << 5;
}
constexpr uint32_t a64_blr(unsigned rn)
{
    return 0xd63f0000u | rn << 5;
}
constexpr uint32_t a64_ret(unsigned rn)
{
    return 0xd65f0000u | rn << 5;
}
constexpr uint32_t a64_adr(unsigned rd, int64_t off)
{
    return 0x10000000u | (static_cast<uint32_t>(off) & 3) << 29 |
           (static_cast<uint32_t>(off >> 2) & 0x7ffff) << 5 | rd;
}
constexpr uint32_t a64_adrp(unsigned rd, int64_t pages)
{
    return 0x90000000u | (static_cast<uint32_t>(pages) & 3) << 29 |
           (static_cast<uint32_t>(pages >> 2) & 0x7ffff) << 5 | rd;
}
inline constexpr auto A64_NOP = 0xd503201fu;

} // namespace as

#endif
