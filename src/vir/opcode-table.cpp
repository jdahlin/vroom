/*
 * opcode-table.c: the opcode table: one row per opcode, read by the printer, the parser and the verifier
 * so that the three cannot disagree (SPEC-vir.md 7.3, 8.1).
 *
 * A row holds the opcode's text name, its format (how many and what kind of operands), the type
 * rule, the flags it accepts and its effects.  Adding an opcode means adding its enum value in
 * include/vir/vir.h and one row here; print.c, parse.c and verify.c then know it, and the lowerings
 * (arch/a64/vir, arch/x64/vir) must handle it.
 */
#include "vir-internal.h"

#define R(op, nm, fm, tm, a, b, c, fl, ef)                                     \
    [op] = {                                                                   \
        nm,                                                                    \
        op,                                                                    \
        fm,                                                                    \
        tm,                                                                    \
        {VIR_OPERAND_KIND_##a, VIR_OPERAND_KIND_##b, VIR_OPERAND_KIND_##c},    \
        fl,                                                                    \
        ef}
#define VIR_OPCODE_TABLE_ARITHMETIC_FLAGS                                      \
    (vir::VIR_INSN_FLAG_NSW | vir::VIR_INSN_FLAG_NUW)

namespace vir
{

const vir::OpcodeInfo opcode_table[256] = {
    R(vir::VIR_OP_NOP, "nop", vir::VIR_FORM_NONE, vir::VIR_TYPE_MASK_V, NONE,
      NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_ICONST, "iconst", vir::VIR_FORM_CONST,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_PTR, NONE, IMM, IMM, 0,
      vir::VIR_EFFECT_P),
    R(vir::VIR_OP_FCONST, "fconst", vir::VIR_FORM_CONST, vir::VIR_TYPE_MASK_F,
      NONE, IMM, IMM, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_SYMADDR, "symaddr", vir::VIR_FORM_CONST,
      vir::VIR_TYPE_MASK_PTR, SYMREF, IMM, IMM, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_SLOTADDR, "slotaddr", vir::VIR_FORM_CONST,
      vir::VIR_TYPE_MASK_PTR, IMM, IMM, IMM, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_LABELADDR, "labeladdr", vir::VIR_FORM_CONST,
      vir::VIR_TYPE_MASK_PTR, BLK, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_BPARAM, "bparam", vir::VIR_FORM_BPARAM,
      vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_VEC | vir::VIR_TYPE_MASK_WIDE,
      NONE, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_PARAM, "param", vir::VIR_FORM_PARAM,
      vir::VIR_TYPE_MASK_I64 | vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_PTR |
          vir::VIR_TYPE_MASK_I64X2 | vir::VIR_TYPE_MASK_WIDE,
      IMM, IMM, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_PROJ, "proj", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_I64X2 |
          vir::VIR_TYPE_MASK_WIDE,
      MULTI, IMM, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_ADD, "add", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI | vir::VIR_TYPE_MASK_I16X8,
      T, T, NONE, VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::VIR_OP_SUB, "sub", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI | vir::VIR_TYPE_MASK_I16X8,
      T, T, NONE, VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::VIR_OP_MUL, "mul", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_I32X4, T, T, NONE,
      VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::VIR_OP_SDIV, "sdiv", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, T,
      NONE, vir::VIR_INSN_FLAG_EXACT, vir::VIR_EFFECT_U),
    R(vir::VIR_OP_UDIV, "udiv", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, T,
      NONE, vir::VIR_INSN_FLAG_EXACT, vir::VIR_EFFECT_U),
    R(vir::VIR_OP_SREM, "srem", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, T,
      NONE, 0, vir::VIR_EFFECT_U),
    R(vir::VIR_OP_UREM, "urem", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, T,
      NONE, 0, vir::VIR_EFFECT_U),
    R(vir::VIR_OP_AND, "and", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI | vir::VIR_TYPE_MASK_I16X8,
      T, T, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_OR, "or", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI | vir::VIR_TYPE_MASK_I16X8,
      T, T, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_XOR, "xor", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI | vir::VIR_TYPE_MASK_I16X8,
      T, T, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_SHL, "shl", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, T,
      NONE, VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::VIR_OP_LSHR, "lshr", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, T,
      NONE, vir::VIR_INSN_FLAG_EXACT, vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::VIR_OP_ASHR, "ashr", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, T,
      NONE, vir::VIR_INSN_FLAG_EXACT, vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::VIR_OP_CRC32C64, "crc32c64", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I64, I64, I64, NONE, 3, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_UMULHI, "umulhi", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I64,
      I64, I64, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_SMULHI, "smulhi", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I64,
      I64, I64, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_NEG, "neg", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI, T, NONE, NONE,
      VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::VIR_OP_NOT, "not", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI, T, NONE, NONE, 0,
      vir::VIR_EFFECT_P),
    R(vir::VIR_OP_CLZ, "clz", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, NONE,
      NONE, vir::VIR_INSN_FLAG_NZ, vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::VIR_OP_CTZ, "ctz", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, NONE,
      NONE, vir::VIR_INSN_FLAG_NZ, vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::VIR_OP_POPCNT, "popcnt", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T,
      NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_BSWAP, "bswap", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T,
      NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_EXT, "ext", vir::VIR_FORM_EXT, vir::VIR_TYPE_MASK_I, I, NONE,
      NONE, 7, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_TRUNC, "trunc", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I32,
      I64, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_ICMP, "icmp", vir::VIR_FORM_CC, vir::VIR_TYPE_MASK_I32, X, X,
      NONE, 15, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_FCMP, "fcmp", vir::VIR_FORM_CC, vir::VIR_TYPE_MASK_I32, FP,
      FP, NONE, 15, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_SELECT, "select", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_VEC, I, T, T, 0,
      vir::VIR_EFFECT_P),
    R(vir::VIR_OP_FADD, "fadd", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, T, NONE, 0,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_FSUB, "fsub", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, T, NONE, 0,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_FMUL, "fmul", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, T, NONE, 0,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_FDIV, "fdiv", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, T, NONE, 0,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_FNEG, "fneg", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, NONE, NONE, 0,
      vir::VIR_EFFECT_P),
    R(vir::VIR_OP_FABS, "fabs", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, NONE, NONE, 0,
      vir::VIR_EFFECT_P),
    R(vir::VIR_OP_FSQRT, "fsqrt", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, NONE, NONE, 0,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_FMA, "fma", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, T, T,
      vir::VIR_INSN_FLAG_NEGP | vir::VIR_INSN_FLAG_NEGC,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_FEXT, "fext", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_F64, F32,
      NONE, NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_FTRUNC, "ftrunc", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_F32,
      F64, NONE, NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_HEXT, "hext", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_F, I32,
      NONE, NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_HTRUNC, "htrunc", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I32,
      F, NONE, NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_S2F, "s2f", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_F, I, NONE,
      NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_U2F, "u2f", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_F, I, NONE,
      NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_F2S, "f2s", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, F, NONE,
      NONE, 0, vir::VIR_EFFECT_U),
    R(vir::VIR_OP_F2U, "f2u", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, F, NONE,
      NONE, 0, vir::VIR_EFFECT_U),
    R(vir::VIR_OP_BITCAST, "bitcast", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VEC |
          vir::VIR_TYPE_MASK_I16X8,
      BITC, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_PTRADD, "ptradd", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_PTR,
      PTR, I64, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_PSUB, "psub", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I64, PTR,
      PTR, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_P2I, "p2i", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I64, PTR,
      NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_I2P, "i2p", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_PTR, I64,
      NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_LOAD, "load", vir::VIR_FORM_LOAD,
      vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_VEC |
          vir::VIR_TYPE_MASK_I16X8 | vir::VIR_TYPE_MASK_WIDE,
      PTR, IMM, NONE, 0x1f7, vir::VIR_EFFECT_R | vir::VIR_EFFECT_U),
    R(vir::VIR_OP_STORE, "store", vir::VIR_FORM_STORE, vir::VIR_TYPE_MASK_V,
      PTR, ANY, IMM, 0x1f3, vir::VIR_EFFECT_W | vir::VIR_EFFECT_U),
    R(vir::VIR_OP_MEMCPY, "memcpy", vir::VIR_FORM_MEMCPY, vir::VIR_TYPE_MASK_V,
      PTR, PTR, CONSTV, 0xff0,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W | vir::VIR_EFFECT_U),
    R(vir::VIR_OP_MEMSET, "memset", vir::VIR_FORM_MEMCPY, vir::VIR_TYPE_MASK_V,
      PTR, I32, CONSTV, 0x0f0, vir::VIR_EFFECT_W | vir::VIR_EFFECT_U),
    R(vir::VIR_OP_ALOAD, "aload", vir::VIR_FORM_ATOM, vir::VIR_TYPE_MASK_I, PTR,
      NONE, NONE, 0x1f3,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_U | vir::VIR_EFFECT_A),
    R(vir::VIR_OP_ASTORE, "astore", vir::VIR_FORM_ATOM, vir::VIR_TYPE_MASK_V,
      PTR, I, NONE, 0x1f3,
      vir::VIR_EFFECT_W | vir::VIR_EFFECT_U | vir::VIR_EFFECT_A),
    R(vir::VIR_OP_AXCHG, "axchg", vir::VIR_FORM_ATOM, vir::VIR_TYPE_MASK_I, PTR,
      T, NONE, 0x1f3,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W | vir::VIR_EFFECT_U |
          vir::VIR_EFFECT_A),
    R(vir::VIR_OP_AXADD, "axadd", vir::VIR_FORM_ATOM, vir::VIR_TYPE_MASK_I, PTR,
      T, NONE, 0x1f3,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W | vir::VIR_EFFECT_U |
          vir::VIR_EFFECT_A),
    R(vir::VIR_OP_ACAS, "acas", vir::VIR_FORM_ATOM, vir::VIR_TYPE_MASK_I, PTR,
      T, T, 0x1f3,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W | vir::VIR_EFFECT_U |
          vir::VIR_EFFECT_A),
    R(vir::VIR_OP_AFENCE, "afence", vir::VIR_FORM_NONE, vir::VIR_TYPE_MASK_V,
      NONE, NONE, NONE, 0, vir::VIR_EFFECT_A),
    R(vir::VIR_OP_CALL, "call", vir::VIR_FORM_CALL,
      vir::VIR_TYPE_MASK_V | vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_MULTI |
          vir::VIR_TYPE_MASK_I64X2 | vir::VIR_TYPE_MASK_WIDE,
      PTR, SIG, EXT,
      vir::VIR_INSN_FLAG_CALL_NORETURN | vir::VIR_INSN_FLAG_CALL_PURE |
          vir::VIR_INSN_FLAG_CALL_CONST | vir::VIR_INSN_FLAG_CALL_MUSTTAIL,
      vir::VIR_EFFECT_C),
    R(vir::VIR_OP_VA_START, "va_start", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V,
      PTR, NONE, NONE, 0, vir::VIR_EFFECT_W),
    R(vir::VIR_OP_VA_ARG, "va_arg", vir::VIR_FORM_VAARG, vir::VIR_TYPE_MASK_PTR,
      PTR, GRP, NONE, 0,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W | vir::VIR_EFFECT_U),
    R(vir::VIR_OP_TLSADDR, "tlsaddr", vir::VIR_FORM_TLS, vir::VIR_TYPE_MASK_PTR,
      SYMREF, IMM, NONE, 0, vir::VIR_EFFECT_R),
    R(vir::VIR_OP_ASM, "asm", vir::VIR_FORM_ASM,
      vir::VIR_TYPE_MASK_V | vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_VEC |
          vir::VIR_TYPE_MASK_MULTI,
      TPL, EXT, NONE, 0, vir::VIR_EFFECT_C),
    R(vir::VIR_OP_BARRIER, "barrier", vir::VIR_FORM_NONE, vir::VIR_TYPE_MASK_V,
      NONE, NONE, NONE, 7, /* vir::VirBarrierKind */
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::VIR_OP_FRAMEADDR, "frameaddr", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_PTR, IMM, NONE, NONE, 0, vir::VIR_EFFECT_R),
    R(vir::VIR_OP_RETADDR, "retaddr", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_PTR,
      IMM, NONE, NONE, 0, vir::VIR_EFFECT_R),
    /* the stack pointer moves: ordered against each other and every memory access */
    R(vir::VIR_OP_ALLOCA, "alloca", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_PTR,
      I64, NONE, NONE, 0, vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::VIR_OP_STACKSAVE, "stacksave", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_PTR, NONE, NONE, NONE, 0,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::VIR_OP_STACKRESTORE, "stackrestore", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_V, PTR, NONE, NONE, 0,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::VIR_OP_SETJMP, "setjmp", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I32,
      PTR, NONE, NONE, 0, vir::VIR_EFFECT_C),
    R(vir::VIR_OP_LONGJMP, "longjmp", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V,
      PTR, NONE, NONE, 0, vir::VIR_EFFECT_T),
    R(vir::VIR_OP_X87, "x87", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_V | vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_F, PTR,
      ANY, IMM, 0, vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::VIR_OP_HINT, "hint", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V, IMM,
      NONE, NONE, 0, vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::VIR_OP_FPCONTROL, "fpcontrol", vir::VIR_FORM_NONE,
      vir::VIR_TYPE_MASK_I64, NONE, NONE, NONE, 0, vir::VIR_EFFECT_R),
    R(vir::VIR_OP_DEBUGTRAP, "debugtrap", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_V, IMM, NONE, NONE, 0,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::VIR_OP_VSPLAT, "vsplat", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_VEC | vir::VIR_TYPE_MASK_I16X8 |
          vir::VIR_TYPE_MASK_WIDE,
      ELEM, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_VSERIES, "vseries", vir::VIR_FORM_NONE, vir::VIR_TYPE_MASK_VI,
      NONE, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_VICMP, "vicmp", vir::VIR_FORM_CC, vir::VIR_TYPE_MASK_VI, T, T,
      NONE, 15, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_VFCMP, "vfcmp", vir::VIR_FORM_CC, vir::VIR_TYPE_MASK_VI, VF,
      VF, NONE, 15, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_VBITSEL, "vbitsel", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_VEC,
      VI, T, T, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_VS2F, "vs2f", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_VF, VI,
      NONE, NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::VIR_OP_VREV, "vrev", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_VEC, T,
      NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_VINSERT, "vinsert", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_VEC,
      T, ELEM, IMM, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_VEXTRACT, "vextract", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_F, VLANES, IMM, NONE, 0,
      vir::VIR_EFFECT_P),
    R(vir::VIR_OP_X86, "x86", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_VEC | vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_WIDE,
      ANY, ANY, IMM, 0, vir::VIR_EFFECT_P),
    /* (not pure, so it stays; it writes nothing, so loads forward past it) */
    R(vir::VIR_OP_PREFETCH, "prefetch", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V,
      PTR, IMM, NONE, 0, vir::VIR_EFFECT_U),
    R(vir::VIR_OP_X86_GATHER, "x86gather", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_WIDE, ANY, PTR, IMM, 0,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_U),
    R(vir::VIR_OP_X86_DOT, "x86dot", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_WIDE,
      T, T, ANY,
      vir::VIR_INSN_FLAG_DOT_FMA | vir::VIR_INSN_FLAG_DOT_BLEND |
          vir::VIR_INSN_FLAG_DOT_MASK_BLEND_PS |
          vir::VIR_INSN_FLAG_DOT_MASK_BLEND_D | vir::VIR_INSN_FLAG_DOT_PERMI2PD,
      vir::VIR_EFFECT_P),
    R(vir::VIR_OP_VREDUCE, "vreduce", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I,
      VRED, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::VIR_OP_BR, "br", vir::VIR_FORM_BR, vir::VIR_TYPE_MASK_V, BLK, NONE,
      EXT, 0, vir::VIR_EFFECT_T),
    R(vir::VIR_OP_BRIF, "brif", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V, I, BLK,
      BLK, vir::VIR_INSN_FLAG_LIKELY | vir::VIR_INSN_FLAG_UNLIKELY,
      vir::VIR_EFFECT_T),
    R(vir::VIR_OP_SWITCH, "switch", vir::VIR_FORM_SWITCH, vir::VIR_TYPE_MASK_V,
      I, BLK, EXT, 0, vir::VIR_EFFECT_T),
    R(vir::VIR_OP_IBR, "ibr", vir::VIR_FORM_IBR, vir::VIR_TYPE_MASK_V, PTR,
      NONE, EXT, 0, vir::VIR_EFFECT_T),
    R(vir::VIR_OP_ASMGOTO, "asmgoto", vir::VIR_FORM_ASMGOTO,
      vir::VIR_TYPE_MASK_V | vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_VEC |
          vir::VIR_TYPE_MASK_MULTI,
      TPL, EXT, EXT, 0, vir::VIR_EFFECT_T | vir::VIR_EFFECT_C),
    R(vir::VIR_OP_RET, "ret", vir::VIR_FORM_RET, vir::VIR_TYPE_MASK_V, NONE,
      NONE, EXT, 0, vir::VIR_EFFECT_T),
    R(vir::VIR_OP_TRAP, "trap", vir::VIR_FORM_NONE, vir::VIR_TYPE_MASK_V, NONE,
      NONE, NONE, 0, vir::VIR_EFFECT_T),
    /* exceptions (8.8): invoke as call, its successors after its values in extra[c] */
    R(vir::VIR_OP_INVOKE, "invoke", vir::VIR_FORM_INVOKE,
      vir::VIR_TYPE_MASK_V | vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_MULTI |
          vir::VIR_TYPE_MASK_I64X2 | vir::VIR_TYPE_MASK_WIDE,
      PTR, SIG, EXT,
      vir::VIR_INSN_FLAG_CALL_NORETURN | vir::VIR_INSN_FLAG_CALL_PURE |
          vir::VIR_INSN_FLAG_CALL_CONST,
      vir::VIR_EFFECT_T | vir::VIR_EFFECT_C),
    R(vir::VIR_OP_RESUME, "resume", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V,
      PTR, NONE, NONE, 0, vir::VIR_EFFECT_T),
    R(vir::VIR_OP_LANDINGPAD, "landingpad", vir::VIR_FORM_LANDINGPAD,
      vir::VIR_TYPE_MASK_MULTI, EXT, NONE, NONE, 0, vir::VIR_EFFECT_C),
    R(vir::VIR_OP_EHTYPEID, "ehtypeid", vir::VIR_FORM_SYMBOL,
      vir::VIR_TYPE_MASK_I32, SYMREF, NONE, NONE, 0, vir::VIR_EFFECT_P),
};

const char *const type_names[vir::VIR_TYPE_COUNT] = {
    "void",  "i32",   "i64",   "f32",   "f64",   "ptr",   "multi",
    "f32x4", "i32x4", "f64x2", "i64x2", "i16x8", "i64x4", "i64x8"};
const char *const integer_condition_names[10] = {
    "eq", "ne", "slt", "sle", "sgt", "sge", "ult", "ule", "ugt", "uge"};
const char *const float_condition_names[8] = {"oeq", "une", "olt", "ole",
                                              "ogt", "oge", "uno", "one"};

const vir::OpcodeInfo *opcode_find(const char *s, size_t n)
{
    for (int i = 0; i < 128; i++) {
        const char *nm = vir::opcode_table[i].name;

        if (nm && strlen(nm) == n && !memcmp(nm, s, n))
            return &vir::opcode_table[i];
    }
    return nullptr;
}

bool opcode_is_constant(uint32_t op)
{
    return op >= vir::VIR_OP_ICONST && op <= vir::VIR_OP_LABELADDR;
}
bool opcode_is_terminator(uint32_t op)
{
    return (op >= vir::VIR_OP_BR && op <= vir::VIR_OP_TRAP &&
            vir::opcode_table[op].name) ||
           op == vir::VIR_OP_INVOKE || op == vir::VIR_OP_RESUME ||
           op == vir::VIR_OP_LONGJMP;
}

uint32_t type_size(uint32_t ty)
{
    if (ty == vir::VIR_TYPE_I32 || ty == vir::VIR_TYPE_F32) {
        return 4;
    } else if (ty == vir::VIR_TYPE_I64 || ty == vir::VIR_TYPE_F64 ||
               ty == vir::VIR_TYPE_PTR) {
        return 8;
    } else if (ty == vir::VIR_TYPE_I64X4) {
        return 32;
    } else if (ty == vir::VIR_TYPE_I64X8) {
        return 64;
    } else if (vir::type_is_vector(ty)) {
        return 16;
    } else {
        return 0;
    }
}

uint32_t operand_type_fixed(uint32_t op, uint32_t ty, uint32_t k)
{
    uint32_t selected;
    if (k > 2) {
        selected = 2;
    } else {
        selected = k;
    }
    switch (vir::opcode_table[op & 255].operand_kinds[selected]) {
    case vir::VIR_OPERAND_KIND_T:
        return ty;
    case vir::VIR_OPERAND_KIND_I32:
        return vir::VIR_TYPE_I32;
    case vir::VIR_OPERAND_KIND_F32:
        return vir::VIR_TYPE_F32;
    case vir::VIR_OPERAND_KIND_I64:
    case vir::VIR_OPERAND_KIND_CONSTV:
        return vir::VIR_TYPE_I64;
    case vir::VIR_OPERAND_KIND_F64:
        return vir::VIR_TYPE_F64;
    case vir::VIR_OPERAND_KIND_PTR:
        return vir::VIR_TYPE_PTR;
    case vir::VIR_OPERAND_KIND_VI:
        return vir::type_vector_integer(ty);
    case vir::VIR_OPERAND_KIND_VF:
        return vir::type_vector_float(ty);
    case vir::VIR_OPERAND_KIND_ELEM:
        return vir::type_element(ty);
    case vir::VIR_OPERAND_KIND_VLANES: {
        if (ty == vir::VIR_TYPE_I32) {
            return vir::VIR_TYPE_I32X4;
        } else if (ty == vir::VIR_TYPE_I64) {
            return vir::VIR_TYPE_I64X2;
        } else if (ty == vir::VIR_TYPE_F32) {
            return vir::VIR_TYPE_F32X4;
        } else if (ty == vir::VIR_TYPE_F64) {
            return vir::VIR_TYPE_F64X2;
        } else {
            return vir::VIR_TYPE_VOID;
        }
    }
    case vir::VIR_OPERAND_KIND_VRED: {
        if (ty == vir::VIR_TYPE_I32) {
            return vir::VIR_TYPE_I32X4;
        } else if (ty == vir::VIR_TYPE_I64) {
            return vir::VIR_TYPE_I64X2;
        } else {
            return vir::VIR_TYPE_VOID;
        }
    }
    case vir::VIR_OPERAND_KIND_BITC: {
        if (ty == vir::VIR_TYPE_I32) {
            return vir::VIR_TYPE_F32;
        } else if (ty == vir::VIR_TYPE_F32) {
            return vir::VIR_TYPE_I32;
        } else if (ty == vir::VIR_TYPE_I64) {
            return vir::VIR_TYPE_F64;
        } else if (ty == vir::VIR_TYPE_F64) {
            return vir::VIR_TYPE_I64;
        } else {
            return vir::VIR_TYPE_VOID;
        }
    }
    default:
        return vir::VIR_TYPE_VOID;
    }
}

} // namespace vir
