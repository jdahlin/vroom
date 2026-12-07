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
    [std::to_underlying(op)] = {                                               \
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

const vir::OpcodeInfo opcode_table[vir::op_count] = {
    R(vir::Op::Nop, "nop", vir::VIR_FORM_NONE, vir::VIR_TYPE_MASK_V, NONE, NONE,
      NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Iconst, "iconst", vir::VIR_FORM_CONST,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_PTR, NONE, IMM, IMM, 0,
      vir::VIR_EFFECT_P),
    R(vir::Op::Fconst, "fconst", vir::VIR_FORM_CONST, vir::VIR_TYPE_MASK_F,
      NONE, IMM, IMM, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Symaddr, "symaddr", vir::VIR_FORM_CONST, vir::VIR_TYPE_MASK_PTR,
      SYMREF, IMM, IMM, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Slotaddr, "slotaddr", vir::VIR_FORM_CONST,
      vir::VIR_TYPE_MASK_PTR, IMM, IMM, IMM, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Labeladdr, "labeladdr", vir::VIR_FORM_CONST,
      vir::VIR_TYPE_MASK_PTR, BLK, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Bparam, "bparam", vir::VIR_FORM_BPARAM,
      vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_VEC | vir::VIR_TYPE_MASK_WIDE,
      NONE, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Param, "param", vir::VIR_FORM_PARAM,
      vir::VIR_TYPE_MASK_I64 | vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_PTR |
          vir::VIR_TYPE_MASK_I64X2 | vir::VIR_TYPE_MASK_WIDE,
      IMM, IMM, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Proj, "proj", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_VEC | vir::VIR_TYPE_MASK_WIDE,
      MULTI, IMM, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Add, "add", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI | vir::VIR_TYPE_MASK_I16X8,
      T, T, NONE, VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::Op::Sub, "sub", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI | vir::VIR_TYPE_MASK_I16X8,
      T, T, NONE, VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::Op::Mul, "mul", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_I32X4, T, T, NONE,
      VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::Op::Sdiv, "sdiv", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, T,
      NONE, vir::VIR_INSN_FLAG_EXACT, vir::VIR_EFFECT_U),
    R(vir::Op::Udiv, "udiv", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, T,
      NONE, vir::VIR_INSN_FLAG_EXACT, vir::VIR_EFFECT_U),
    R(vir::Op::Srem, "srem", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, T,
      NONE, 0, vir::VIR_EFFECT_U),
    R(vir::Op::Urem, "urem", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, T,
      NONE, 0, vir::VIR_EFFECT_U),
    R(vir::Op::And, "and", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI | vir::VIR_TYPE_MASK_I16X8,
      T, T, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Or, "or", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI | vir::VIR_TYPE_MASK_I16X8,
      T, T, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Xor, "xor", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI | vir::VIR_TYPE_MASK_I16X8,
      T, T, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Shl, "shl", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, I, NONE,
      VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::Op::Lshr, "lshr", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, I,
      NONE, vir::VIR_INSN_FLAG_EXACT, vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::Op::Ashr, "ashr", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, I,
      NONE, vir::VIR_INSN_FLAG_EXACT, vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::Op::Crc32c64, "crc32c64", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I64,
      I64, I64, NONE, 3, vir::VIR_EFFECT_P),
    R(vir::Op::Umulhi, "umulhi", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I64, I64,
      I64, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Smulhi, "smulhi", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I64, I64,
      I64, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Neg, "neg", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI, T, NONE, NONE,
      VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::Op::Not, "not", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_VI, T, NONE, NONE, 0,
      vir::VIR_EFFECT_P),
    R(vir::Op::Clz, "clz", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, NONE,
      NONE, vir::VIR_INSN_FLAG_NZ, vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::Op::Ctz, "ctz", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, NONE,
      NONE, vir::VIR_INSN_FLAG_NZ, vir::VIR_EFFECT_P | vir::VIR_EFFECT_UF),
    R(vir::Op::Popcnt, "popcnt", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T,
      NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Bswap, "bswap", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, T, NONE,
      NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Ext, "ext", vir::VIR_FORM_EXT, vir::VIR_TYPE_MASK_I, I, NONE,
      NONE, 7, vir::VIR_EFFECT_P),
    R(vir::Op::Trunc, "trunc", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I32, I64,
      NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Icmp, "icmp", vir::VIR_FORM_CC, vir::VIR_TYPE_MASK_I32, X, X,
      NONE, 15, vir::VIR_EFFECT_P),
    R(vir::Op::Fcmp, "fcmp", vir::VIR_FORM_CC, vir::VIR_TYPE_MASK_I32, FP, FP,
      NONE, 15, vir::VIR_EFFECT_P),
    R(vir::Op::Select, "select", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_VEC, I, T, T, 0,
      vir::VIR_EFFECT_P),
    R(vir::Op::Fadd, "fadd", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, T, NONE, 0,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::Fsub, "fsub", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, T, NONE, 0,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::Fmul, "fmul", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, T, NONE, 0,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::Fdiv, "fdiv", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, T, NONE, 0,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::Fneg, "fneg", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, NONE, NONE, 0,
      vir::VIR_EFFECT_P),
    R(vir::Op::Fabs, "fabs", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, NONE, NONE, 0,
      vir::VIR_EFFECT_P),
    R(vir::Op::Fsqrt, "fsqrt", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, NONE, NONE, 0,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::Fma, "fma", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VF, T, T, T,
      vir::VIR_INSN_FLAG_NEGP | vir::VIR_INSN_FLAG_NEGC,
      vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::Fext, "fext", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_F64, F32,
      NONE, NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::Ftrunc, "ftrunc", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_F32, F64,
      NONE, NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::Hext, "hext", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_F, I32, NONE,
      NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::Htrunc, "htrunc", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I32, F,
      NONE, NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::S2f, "s2f", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_F, I, NONE,
      NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::U2f, "u2f", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_F, I, NONE,
      NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::F2s, "f2s", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, F, NONE,
      NONE, 0, vir::VIR_EFFECT_U),
    R(vir::Op::F2u, "f2u", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I, F, NONE,
      NONE, 0, vir::VIR_EFFECT_U),
    R(vir::Op::Bitcast, "bitcast", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_F | vir::VIR_TYPE_MASK_VEC |
          vir::VIR_TYPE_MASK_I16X8,
      BITC, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Ptradd, "ptradd", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_PTR, PTR,
      I64, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Psub, "psub", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I64, PTR,
      PTR, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::P2i, "p2i", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I64, PTR, NONE,
      NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::I2p, "i2p", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_PTR, I64, NONE,
      NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Load, "load", vir::VIR_FORM_LOAD,
      vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_VEC |
          vir::VIR_TYPE_MASK_I16X8 | vir::VIR_TYPE_MASK_WIDE,
      PTR, IMM, NONE, 0x1f7, vir::VIR_EFFECT_R | vir::VIR_EFFECT_U),
    R(vir::Op::Store, "store", vir::VIR_FORM_STORE, vir::VIR_TYPE_MASK_V, PTR,
      ANY, IMM, 0x1f3, vir::VIR_EFFECT_W | vir::VIR_EFFECT_U),
    R(vir::Op::Memcpy, "memcpy", vir::VIR_FORM_MEMCPY, vir::VIR_TYPE_MASK_V,
      PTR, PTR, CONSTV, 0xff0,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W | vir::VIR_EFFECT_U),
    R(vir::Op::Memset, "memset", vir::VIR_FORM_MEMCPY, vir::VIR_TYPE_MASK_V,
      PTR, I32, CONSTV, 0x0f0, vir::VIR_EFFECT_W | vir::VIR_EFFECT_U),
    R(vir::Op::Aload, "aload", vir::VIR_FORM_ATOM, vir::VIR_TYPE_MASK_I, PTR,
      NONE, NONE, 0x1f3,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_U | vir::VIR_EFFECT_A),
    R(vir::Op::Astore, "astore", vir::VIR_FORM_ATOM, vir::VIR_TYPE_MASK_V, PTR,
      I, NONE, 0x1f3,
      vir::VIR_EFFECT_W | vir::VIR_EFFECT_U | vir::VIR_EFFECT_A),
    R(vir::Op::Axchg, "axchg", vir::VIR_FORM_ATOM, vir::VIR_TYPE_MASK_I, PTR, T,
      NONE, 0x1f3,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W | vir::VIR_EFFECT_U |
          vir::VIR_EFFECT_A),
    R(vir::Op::Axadd, "axadd", vir::VIR_FORM_ATOM, vir::VIR_TYPE_MASK_I, PTR, T,
      NONE, 0x1f3,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W | vir::VIR_EFFECT_U |
          vir::VIR_EFFECT_A),
    R(vir::Op::Acas, "acas", vir::VIR_FORM_ATOM, vir::VIR_TYPE_MASK_I, PTR, T,
      T, 0x1f3,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W | vir::VIR_EFFECT_U |
          vir::VIR_EFFECT_A),
    R(vir::Op::Afence, "afence", vir::VIR_FORM_NONE, vir::VIR_TYPE_MASK_V, NONE,
      NONE, NONE, 0, vir::VIR_EFFECT_A),
    R(vir::Op::Call, "call", vir::VIR_FORM_CALL,
      vir::VIR_TYPE_MASK_V | vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_MULTI |
          vir::VIR_TYPE_MASK_I64X2 | vir::VIR_TYPE_MASK_WIDE,
      PTR, SIG, EXT,
      vir::VIR_INSN_FLAG_CALL_NORETURN | vir::VIR_INSN_FLAG_CALL_PURE |
          vir::VIR_INSN_FLAG_CALL_CONST | vir::VIR_INSN_FLAG_CALL_MUSTTAIL,
      vir::VIR_EFFECT_C),
    R(vir::Op::VaStart, "va_start", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V,
      PTR, NONE, NONE, 0, vir::VIR_EFFECT_W),
    R(vir::Op::VaArg, "va_arg", vir::VIR_FORM_VAARG, vir::VIR_TYPE_MASK_PTR,
      PTR, GRP, NONE, 0,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W | vir::VIR_EFFECT_U),
    R(vir::Op::Tlsaddr, "tlsaddr", vir::VIR_FORM_TLS, vir::VIR_TYPE_MASK_PTR,
      SYMREF, IMM, NONE, 0, vir::VIR_EFFECT_R),
    R(vir::Op::Asm, "asm", vir::VIR_FORM_ASM,
      vir::VIR_TYPE_MASK_V | vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_VEC |
          vir::VIR_TYPE_MASK_MULTI,
      TPL, EXT, NONE, 0, vir::VIR_EFFECT_C),
    R(vir::Op::Barrier, "barrier", vir::VIR_FORM_NONE, vir::VIR_TYPE_MASK_V,
      NONE, NONE, NONE, 7, /* vir::BarrierKind */
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::Op::Frameaddr, "frameaddr", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_PTR, IMM, NONE, NONE, 0, vir::VIR_EFFECT_R),
    R(vir::Op::Retaddr, "retaddr", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_PTR,
      IMM, NONE, NONE, 0, vir::VIR_EFFECT_R),
    /* the stack pointer moves: ordered against each other and every memory access */
    R(vir::Op::Alloca, "alloca", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_PTR, I64,
      NONE, NONE, 0, vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::Op::Stacksave, "stacksave", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_PTR, NONE, NONE, NONE, 0,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::Op::Stackrestore, "stackrestore", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_V, PTR, NONE, NONE, 0,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::Op::Setjmp, "setjmp", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I32, PTR,
      NONE, NONE, 0, vir::VIR_EFFECT_C),
    R(vir::Op::Longjmp, "longjmp", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V, PTR,
      NONE, NONE, 0, vir::VIR_EFFECT_T),
    R(vir::Op::X87, "x87", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_V | vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_F, PTR,
      ANY, IMM, 0, vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::Op::Hint, "hint", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V, IMM, NONE,
      NONE, 0, vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::Op::Fpcontrol, "fpcontrol", vir::VIR_FORM_NONE,
      vir::VIR_TYPE_MASK_I64, NONE, NONE, NONE, 0, vir::VIR_EFFECT_R),
    R(vir::Op::Debugtrap, "debugtrap", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V,
      IMM, NONE, NONE, 0, vir::VIR_EFFECT_R | vir::VIR_EFFECT_W),
    R(vir::Op::Vsplat, "vsplat", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_VEC | vir::VIR_TYPE_MASK_I16X8 |
          vir::VIR_TYPE_MASK_WIDE,
      ELEM, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Vseries, "vseries", vir::VIR_FORM_NONE, vir::VIR_TYPE_MASK_VI,
      NONE, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Vicmp, "vicmp", vir::VIR_FORM_CC,
      vir::VIR_TYPE_MASK_VI | vir::VIR_TYPE_MASK_I16X8, T, T, NONE, 15,
      vir::VIR_EFFECT_P),
    R(vir::Op::Vfcmp, "vfcmp", vir::VIR_FORM_CC, vir::VIR_TYPE_MASK_VI, VF, VF,
      NONE, 15, vir::VIR_EFFECT_P),
    R(vir::Op::Vbitsel, "vbitsel", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_VEC,
      VI, T, T, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Vs2f, "vs2f", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_VF, VI, NONE,
      NONE, 0, vir::VIR_EFFECT_P | vir::VIR_EFFECT_F),
    R(vir::Op::Vrev, "vrev", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_VEC, T, NONE,
      NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Vinsert, "vinsert", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_VEC, T,
      ELEM, IMM, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Vextract, "vextract", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_F, VLANES, IMM, NONE, 0,
      vir::VIR_EFFECT_P),
    R(vir::Op::X86, "x86", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_VEC | vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_WIDE |
          vir::VIR_TYPE_MASK_I16X8,
      ANY, ANY, IMM, 0, vir::VIR_EFFECT_P),
    /* (not pure, so it stays; it writes nothing, so loads forward past it) */
    R(vir::Op::Prefetch, "prefetch", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V,
      PTR, IMM, NONE, 0, vir::VIR_EFFECT_U),
    R(vir::Op::X86Gather, "x86gather", vir::VIR_FORM_STD,
      vir::VIR_TYPE_MASK_WIDE, ANY, PTR, IMM, 0,
      vir::VIR_EFFECT_R | vir::VIR_EFFECT_U),
    R(vir::Op::X86Dot, "x86dot", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_WIDE, T,
      T, ANY,
      vir::VIR_INSN_FLAG_DOT_FMA | vir::VIR_INSN_FLAG_DOT_BLEND |
          vir::VIR_INSN_FLAG_DOT_MASK_BLEND_PS |
          vir::VIR_INSN_FLAG_DOT_MASK_BLEND_D | vir::VIR_INSN_FLAG_DOT_PERMI2PD,
      vir::VIR_EFFECT_P),
    R(vir::Op::Vreduce, "vreduce", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_I,
      VRED, NONE, NONE, 0, vir::VIR_EFFECT_P),
    R(vir::Op::Br, "br", vir::VIR_FORM_BR, vir::VIR_TYPE_MASK_V, BLK, NONE, EXT,
      0, vir::VIR_EFFECT_T),
    R(vir::Op::Brif, "brif", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V, I, BLK,
      BLK, vir::VIR_INSN_FLAG_LIKELY | vir::VIR_INSN_FLAG_UNLIKELY,
      vir::VIR_EFFECT_T),
    R(vir::Op::Switch, "switch", vir::VIR_FORM_SWITCH, vir::VIR_TYPE_MASK_V, I,
      BLK, EXT, 0, vir::VIR_EFFECT_T),
    R(vir::Op::Ibr, "ibr", vir::VIR_FORM_IBR, vir::VIR_TYPE_MASK_V, PTR, NONE,
      EXT, 0, vir::VIR_EFFECT_T),
    R(vir::Op::Asmgoto, "asmgoto", vir::VIR_FORM_ASMGOTO,
      vir::VIR_TYPE_MASK_V | vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_VEC |
          vir::VIR_TYPE_MASK_MULTI,
      TPL, EXT, EXT, 0, vir::VIR_EFFECT_T | vir::VIR_EFFECT_C),
    R(vir::Op::Ret, "ret", vir::VIR_FORM_RET, vir::VIR_TYPE_MASK_V, NONE, NONE,
      EXT, 0, vir::VIR_EFFECT_T),
    R(vir::Op::Trap, "trap", vir::VIR_FORM_NONE, vir::VIR_TYPE_MASK_V, NONE,
      NONE, NONE, 0, vir::VIR_EFFECT_T),
    /* exceptions (8.8): invoke as call, its successors after its values in extra[c] */
    R(vir::Op::Invoke, "invoke", vir::VIR_FORM_INVOKE,
      vir::VIR_TYPE_MASK_V | vir::VIR_TYPE_MASK_ANY | vir::VIR_TYPE_MASK_MULTI |
          vir::VIR_TYPE_MASK_I64X2 | vir::VIR_TYPE_MASK_WIDE,
      PTR, SIG, EXT,
      vir::VIR_INSN_FLAG_CALL_NORETURN | vir::VIR_INSN_FLAG_CALL_PURE |
          vir::VIR_INSN_FLAG_CALL_CONST,
      vir::VIR_EFFECT_T | vir::VIR_EFFECT_C),
    R(vir::Op::Resume, "resume", vir::VIR_FORM_STD, vir::VIR_TYPE_MASK_V, PTR,
      NONE, NONE, 0, vir::VIR_EFFECT_T),
    R(vir::Op::Landingpad, "landingpad", vir::VIR_FORM_LANDINGPAD,
      vir::VIR_TYPE_MASK_MULTI, EXT, NONE, NONE, 0, vir::VIR_EFFECT_C),
    R(vir::Op::Ehtypeid, "ehtypeid", vir::VIR_FORM_SYMBOL,
      vir::VIR_TYPE_MASK_I32, SYMREF, NONE, NONE, 0, vir::VIR_EFFECT_P),
};

const char *const type_names[vir::type_count] = {
    "void",  "i32",   "i64",   "f32",   "f64",   "ptr",   "multi",
    "f32x4", "i32x4", "f64x2", "i64x2", "i16x8", "i64x4", "i64x8"};
const char *const integer_condition_names[10] = {
    "eq", "ne", "slt", "sle", "sgt", "sge", "ult", "ule", "ugt", "uge"};
const char *const float_condition_names[8] = {"oeq", "une", "olt", "ole",
                                              "ogt", "oge", "uno", "one"};

const vir::OpcodeInfo *opcode_find(const char *s, size_t n)
{
    for (uint32_t i = 0; i < std::to_underlying(vir::Op::TargetFirst); i++) {
        const char *nm = vir::opcode_table[i].name;

        if (nm && strlen(nm) == n && !memcmp(nm, s, n))
            return &vir::opcode_table[i];
    }
    return nullptr;
}

bool opcode_is_constant(vir::Op op)
{
    return op >= vir::Op::Iconst && op <= vir::Op::Labeladdr;
}
bool opcode_is_terminator(vir::Op op)
{
    return (op >= vir::Op::Br && op <= vir::Op::Trap &&
            vir::opcode_info(op).name) ||
           op == vir::Op::Invoke || op == vir::Op::Resume ||
           op == vir::Op::Longjmp;
}

uint32_t type_size(vir::Type ty)
{
    if (ty == vir::Type::I32 || ty == vir::Type::F32) {
        return 4;
    } else if (ty == vir::Type::I64 || ty == vir::Type::F64 ||
               ty == vir::Type::Ptr) {
        return 8;
    } else if (ty == vir::Type::I64x4) {
        return 32;
    } else if (ty == vir::Type::I64x8) {
        return 64;
    } else if (vir::type_is_vector(ty)) {
        return 16;
    } else {
        return 0;
    }
}

vir::Type operand_type_fixed(vir::Op op, vir::Type ty, uint32_t k)
{
    uint32_t selected;
    if (k > 2) {
        selected = 2;
    } else {
        selected = k;
    }
    /* a constant shift count is T unless its text says otherwise */
    if (selected == 1 &&
        (op == vir::Op::Shl || op == vir::Op::Lshr || op == vir::Op::Ashr))
        return ty;
    switch (vir::opcode_info(op).operand_kinds[selected]) {
    case vir::VIR_OPERAND_KIND_T:
        return ty;
    case vir::VIR_OPERAND_KIND_I32:
        return vir::Type::I32;
    case vir::VIR_OPERAND_KIND_F32:
        return vir::Type::F32;
    case vir::VIR_OPERAND_KIND_I64:
    case vir::VIR_OPERAND_KIND_CONSTV:
        return vir::Type::I64;
    case vir::VIR_OPERAND_KIND_F64:
        return vir::Type::F64;
    case vir::VIR_OPERAND_KIND_PTR:
        return vir::Type::Ptr;
    case vir::VIR_OPERAND_KIND_VI:
        return vir::type_vector_integer(ty);
    case vir::VIR_OPERAND_KIND_VF:
        return vir::type_vector_float(ty);
    case vir::VIR_OPERAND_KIND_ELEM:
        return vir::type_element(ty);
    case vir::VIR_OPERAND_KIND_VLANES: {
        if (ty == vir::Type::I32) {
            return vir::Type::I32x4;
        } else if (ty == vir::Type::I64) {
            return vir::Type::I64x2;
        } else if (ty == vir::Type::F32) {
            return vir::Type::F32x4;
        } else if (ty == vir::Type::F64) {
            return vir::Type::F64x2;
        } else {
            return vir::Type::Void;
        }
    }
    case vir::VIR_OPERAND_KIND_VRED: {
        if (ty == vir::Type::I32) {
            return vir::Type::I32x4;
        } else if (ty == vir::Type::I64) {
            return vir::Type::I64x2;
        } else {
            return vir::Type::Void;
        }
    }
    case vir::VIR_OPERAND_KIND_BITC: {
        if (ty == vir::Type::I32) {
            return vir::Type::F32;
        } else if (ty == vir::Type::F32) {
            return vir::Type::I32;
        } else if (ty == vir::Type::I64) {
            return vir::Type::F64;
        } else if (ty == vir::Type::F64) {
            return vir::Type::I64;
        } else {
            return vir::Type::Void;
        }
    }
    default:
        return vir::Type::Void;
    }
}

} // namespace vir
