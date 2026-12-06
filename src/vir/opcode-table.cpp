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
    (vir::VirInsnFlagNsw | vir::VirInsnFlagNuw)

namespace vir
{

const vir::OpcodeInfo opcode_table[vir::op_count] = {
    R(vir::Op::Nop, "nop", vir::VirFormNone, vir::VirTypeMaskV, NONE, NONE,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::Iconst, "iconst", vir::VirFormConst,
      vir::VirTypeMaskI | vir::VirTypeMaskPtr, NONE, IMM, IMM, 0,
      vir::VirEffectP),
    R(vir::Op::Fconst, "fconst", vir::VirFormConst, vir::VirTypeMaskF, NONE,
      IMM, IMM, 0, vir::VirEffectP),
    R(vir::Op::Symaddr, "symaddr", vir::VirFormConst, vir::VirTypeMaskPtr,
      SYMREF, IMM, IMM, 0, vir::VirEffectP),
    R(vir::Op::Slotaddr, "slotaddr", vir::VirFormConst, vir::VirTypeMaskPtr,
      IMM, IMM, IMM, 0, vir::VirEffectP),
    R(vir::Op::Labeladdr, "labeladdr", vir::VirFormConst, vir::VirTypeMaskPtr,
      BLK, NONE, NONE, 0, vir::VirEffectP),
    R(vir::Op::Bparam, "bparam", vir::VirFormBparam,
      vir::VirTypeMaskAny | vir::VirTypeMaskVec | vir::VirTypeMaskWide, NONE,
      NONE, NONE, 0, vir::VirEffectP),
    R(vir::Op::Param, "param", vir::VirFormParam,
      vir::VirTypeMaskI64 | vir::VirTypeMaskF | vir::VirTypeMaskPtr |
          vir::VirTypeMaskI64x2 | vir::VirTypeMaskWide,
      IMM, IMM, NONE, 0, vir::VirEffectP),
    R(vir::Op::Proj, "proj", vir::VirFormStd,
      vir::VirTypeMaskAny | vir::VirTypeMaskVec | vir::VirTypeMaskWide, MULTI,
      IMM, NONE, 0, vir::VirEffectP),
    R(vir::Op::Add, "add", vir::VirFormStd,
      vir::VirTypeMaskI | vir::VirTypeMaskVi | vir::VirTypeMaskI16x8, T, T,
      NONE, VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      vir::VirEffectP | vir::VirEffectUf),
    R(vir::Op::Sub, "sub", vir::VirFormStd,
      vir::VirTypeMaskI | vir::VirTypeMaskVi | vir::VirTypeMaskI16x8, T, T,
      NONE, VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      vir::VirEffectP | vir::VirEffectUf),
    R(vir::Op::Mul, "mul", vir::VirFormStd,
      vir::VirTypeMaskI | vir::VirTypeMaskI32x4, T, T, NONE,
      VIR_OPCODE_TABLE_ARITHMETIC_FLAGS, vir::VirEffectP | vir::VirEffectUf),
    R(vir::Op::Sdiv, "sdiv", vir::VirFormStd, vir::VirTypeMaskI, T, T, NONE,
      vir::VirInsnFlagExact, vir::VirEffectU),
    R(vir::Op::Udiv, "udiv", vir::VirFormStd, vir::VirTypeMaskI, T, T, NONE,
      vir::VirInsnFlagExact, vir::VirEffectU),
    R(vir::Op::Srem, "srem", vir::VirFormStd, vir::VirTypeMaskI, T, T, NONE, 0,
      vir::VirEffectU),
    R(vir::Op::Urem, "urem", vir::VirFormStd, vir::VirTypeMaskI, T, T, NONE, 0,
      vir::VirEffectU),
    R(vir::Op::And, "and", vir::VirFormStd,
      vir::VirTypeMaskI | vir::VirTypeMaskVi | vir::VirTypeMaskI16x8, T, T,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::Or, "or", vir::VirFormStd,
      vir::VirTypeMaskI | vir::VirTypeMaskVi | vir::VirTypeMaskI16x8, T, T,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::Xor, "xor", vir::VirFormStd,
      vir::VirTypeMaskI | vir::VirTypeMaskVi | vir::VirTypeMaskI16x8, T, T,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::Shl, "shl", vir::VirFormStd, vir::VirTypeMaskI, T, T, NONE,
      VIR_OPCODE_TABLE_ARITHMETIC_FLAGS, vir::VirEffectP | vir::VirEffectUf),
    R(vir::Op::Lshr, "lshr", vir::VirFormStd, vir::VirTypeMaskI, T, T, NONE,
      vir::VirInsnFlagExact, vir::VirEffectP | vir::VirEffectUf),
    R(vir::Op::Ashr, "ashr", vir::VirFormStd, vir::VirTypeMaskI, T, T, NONE,
      vir::VirInsnFlagExact, vir::VirEffectP | vir::VirEffectUf),
    R(vir::Op::Crc32c64, "crc32c64", vir::VirFormStd, vir::VirTypeMaskI64, I64,
      I64, NONE, 3, vir::VirEffectP),
    R(vir::Op::Umulhi, "umulhi", vir::VirFormStd, vir::VirTypeMaskI64, I64, I64,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::Smulhi, "smulhi", vir::VirFormStd, vir::VirTypeMaskI64, I64, I64,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::Neg, "neg", vir::VirFormStd,
      vir::VirTypeMaskI | vir::VirTypeMaskVi, T, NONE, NONE,
      VIR_OPCODE_TABLE_ARITHMETIC_FLAGS, vir::VirEffectP | vir::VirEffectUf),
    R(vir::Op::Not, "not", vir::VirFormStd,
      vir::VirTypeMaskI | vir::VirTypeMaskVi, T, NONE, NONE, 0,
      vir::VirEffectP),
    R(vir::Op::Clz, "clz", vir::VirFormStd, vir::VirTypeMaskI, T, NONE, NONE,
      vir::VirInsnFlagNz, vir::VirEffectP | vir::VirEffectUf),
    R(vir::Op::Ctz, "ctz", vir::VirFormStd, vir::VirTypeMaskI, T, NONE, NONE,
      vir::VirInsnFlagNz, vir::VirEffectP | vir::VirEffectUf),
    R(vir::Op::Popcnt, "popcnt", vir::VirFormStd, vir::VirTypeMaskI, T, NONE,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::Bswap, "bswap", vir::VirFormStd, vir::VirTypeMaskI, T, NONE,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::Ext, "ext", vir::VirFormExt, vir::VirTypeMaskI, I, NONE, NONE, 7,
      vir::VirEffectP),
    R(vir::Op::Trunc, "trunc", vir::VirFormStd, vir::VirTypeMaskI32, I64, NONE,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::Icmp, "icmp", vir::VirFormCc, vir::VirTypeMaskI32, X, X, NONE,
      15, vir::VirEffectP),
    R(vir::Op::Fcmp, "fcmp", vir::VirFormCc, vir::VirTypeMaskI32, FP, FP, NONE,
      15, vir::VirEffectP),
    R(vir::Op::Select, "select", vir::VirFormStd,
      vir::VirTypeMaskAny | vir::VirTypeMaskVec, I, T, T, 0, vir::VirEffectP),
    R(vir::Op::Fadd, "fadd", vir::VirFormStd,
      vir::VirTypeMaskF | vir::VirTypeMaskVf, T, T, NONE, 0,
      vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::Fsub, "fsub", vir::VirFormStd,
      vir::VirTypeMaskF | vir::VirTypeMaskVf, T, T, NONE, 0,
      vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::Fmul, "fmul", vir::VirFormStd,
      vir::VirTypeMaskF | vir::VirTypeMaskVf, T, T, NONE, 0,
      vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::Fdiv, "fdiv", vir::VirFormStd,
      vir::VirTypeMaskF | vir::VirTypeMaskVf, T, T, NONE, 0,
      vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::Fneg, "fneg", vir::VirFormStd,
      vir::VirTypeMaskF | vir::VirTypeMaskVf, T, NONE, NONE, 0,
      vir::VirEffectP),
    R(vir::Op::Fabs, "fabs", vir::VirFormStd,
      vir::VirTypeMaskF | vir::VirTypeMaskVf, T, NONE, NONE, 0,
      vir::VirEffectP),
    R(vir::Op::Fsqrt, "fsqrt", vir::VirFormStd,
      vir::VirTypeMaskF | vir::VirTypeMaskVf, T, NONE, NONE, 0,
      vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::Fma, "fma", vir::VirFormStd,
      vir::VirTypeMaskF | vir::VirTypeMaskVf, T, T, T,
      vir::VirInsnFlagNegp | vir::VirInsnFlagNegc,
      vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::Fext, "fext", vir::VirFormStd, vir::VirTypeMaskF64, F32, NONE,
      NONE, 0, vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::Ftrunc, "ftrunc", vir::VirFormStd, vir::VirTypeMaskF32, F64,
      NONE, NONE, 0, vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::Hext, "hext", vir::VirFormStd, vir::VirTypeMaskF, I32, NONE,
      NONE, 0, vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::Htrunc, "htrunc", vir::VirFormStd, vir::VirTypeMaskI32, F, NONE,
      NONE, 0, vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::S2f, "s2f", vir::VirFormStd, vir::VirTypeMaskF, I, NONE, NONE, 0,
      vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::U2f, "u2f", vir::VirFormStd, vir::VirTypeMaskF, I, NONE, NONE, 0,
      vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::F2s, "f2s", vir::VirFormStd, vir::VirTypeMaskI, F, NONE, NONE, 0,
      vir::VirEffectU),
    R(vir::Op::F2u, "f2u", vir::VirFormStd, vir::VirTypeMaskI, F, NONE, NONE, 0,
      vir::VirEffectU),
    R(vir::Op::Bitcast, "bitcast", vir::VirFormStd,
      vir::VirTypeMaskI | vir::VirTypeMaskF | vir::VirTypeMaskVec |
          vir::VirTypeMaskI16x8,
      BITC, NONE, NONE, 0, vir::VirEffectP),
    R(vir::Op::Ptradd, "ptradd", vir::VirFormStd, vir::VirTypeMaskPtr, PTR, I64,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::Psub, "psub", vir::VirFormStd, vir::VirTypeMaskI64, PTR, PTR,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::P2i, "p2i", vir::VirFormStd, vir::VirTypeMaskI64, PTR, NONE,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::I2p, "i2p", vir::VirFormStd, vir::VirTypeMaskPtr, I64, NONE,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::Load, "load", vir::VirFormLoad,
      vir::VirTypeMaskAny | vir::VirTypeMaskVec | vir::VirTypeMaskI16x8 |
          vir::VirTypeMaskWide,
      PTR, IMM, NONE, 0x1f7, vir::VirEffectR | vir::VirEffectU),
    R(vir::Op::Store, "store", vir::VirFormStore, vir::VirTypeMaskV, PTR, ANY,
      IMM, 0x1f3, vir::VirEffectW | vir::VirEffectU),
    R(vir::Op::Memcpy, "memcpy", vir::VirFormMemcpy, vir::VirTypeMaskV, PTR,
      PTR, CONSTV, 0xff0, vir::VirEffectR | vir::VirEffectW | vir::VirEffectU),
    R(vir::Op::Memset, "memset", vir::VirFormMemcpy, vir::VirTypeMaskV, PTR,
      I32, CONSTV, 0x0f0, vir::VirEffectW | vir::VirEffectU),
    R(vir::Op::Aload, "aload", vir::VirFormAtom, vir::VirTypeMaskI, PTR, NONE,
      NONE, 0x1f3, vir::VirEffectR | vir::VirEffectU | vir::VirEffectA),
    R(vir::Op::Astore, "astore", vir::VirFormAtom, vir::VirTypeMaskV, PTR, I,
      NONE, 0x1f3, vir::VirEffectW | vir::VirEffectU | vir::VirEffectA),
    R(vir::Op::Axchg, "axchg", vir::VirFormAtom, vir::VirTypeMaskI, PTR, T,
      NONE, 0x1f3,
      vir::VirEffectR | vir::VirEffectW | vir::VirEffectU | vir::VirEffectA),
    R(vir::Op::Axadd, "axadd", vir::VirFormAtom, vir::VirTypeMaskI, PTR, T,
      NONE, 0x1f3,
      vir::VirEffectR | vir::VirEffectW | vir::VirEffectU | vir::VirEffectA),
    R(vir::Op::Acas, "acas", vir::VirFormAtom, vir::VirTypeMaskI, PTR, T, T,
      0x1f3,
      vir::VirEffectR | vir::VirEffectW | vir::VirEffectU | vir::VirEffectA),
    R(vir::Op::Afence, "afence", vir::VirFormNone, vir::VirTypeMaskV, NONE,
      NONE, NONE, 0, vir::VirEffectA),
    R(vir::Op::Call, "call", vir::VirFormCall,
      vir::VirTypeMaskV | vir::VirTypeMaskAny | vir::VirTypeMaskMulti |
          vir::VirTypeMaskI64x2 | vir::VirTypeMaskWide,
      PTR, SIG, EXT,
      vir::VirInsnFlagCallNoreturn | vir::VirInsnFlagCallPure |
          vir::VirInsnFlagCallConst | vir::VirInsnFlagCallMusttail,
      vir::VirEffectC),
    R(vir::Op::VaStart, "va_start", vir::VirFormStd, vir::VirTypeMaskV, PTR,
      NONE, NONE, 0, vir::VirEffectW),
    R(vir::Op::VaArg, "va_arg", vir::VirFormVaarg, vir::VirTypeMaskPtr, PTR,
      GRP, NONE, 0, vir::VirEffectR | vir::VirEffectW | vir::VirEffectU),
    R(vir::Op::Tlsaddr, "tlsaddr", vir::VirFormTls, vir::VirTypeMaskPtr, SYMREF,
      IMM, NONE, 0, vir::VirEffectR),
    R(vir::Op::Asm, "asm", vir::VirFormAsm,
      vir::VirTypeMaskV | vir::VirTypeMaskAny | vir::VirTypeMaskVec |
          vir::VirTypeMaskMulti,
      TPL, EXT, NONE, 0, vir::VirEffectC),
    R(vir::Op::Barrier, "barrier", vir::VirFormNone, vir::VirTypeMaskV, NONE,
      NONE, NONE, 7, /* vir::BarrierKind */
      vir::VirEffectR | vir::VirEffectW),
    R(vir::Op::Frameaddr, "frameaddr", vir::VirFormStd, vir::VirTypeMaskPtr,
      IMM, NONE, NONE, 0, vir::VirEffectR),
    R(vir::Op::Retaddr, "retaddr", vir::VirFormStd, vir::VirTypeMaskPtr, IMM,
      NONE, NONE, 0, vir::VirEffectR),
    /* the stack pointer moves: ordered against each other and every memory access */
    R(vir::Op::Alloca, "alloca", vir::VirFormStd, vir::VirTypeMaskPtr, I64,
      NONE, NONE, 0, vir::VirEffectR | vir::VirEffectW),
    R(vir::Op::Stacksave, "stacksave", vir::VirFormStd, vir::VirTypeMaskPtr,
      NONE, NONE, NONE, 0, vir::VirEffectR | vir::VirEffectW),
    R(vir::Op::Stackrestore, "stackrestore", vir::VirFormStd, vir::VirTypeMaskV,
      PTR, NONE, NONE, 0, vir::VirEffectR | vir::VirEffectW),
    R(vir::Op::Setjmp, "setjmp", vir::VirFormStd, vir::VirTypeMaskI32, PTR,
      NONE, NONE, 0, vir::VirEffectC),
    R(vir::Op::Longjmp, "longjmp", vir::VirFormStd, vir::VirTypeMaskV, PTR,
      NONE, NONE, 0, vir::VirEffectT),
    R(vir::Op::X87, "x87", vir::VirFormStd,
      vir::VirTypeMaskV | vir::VirTypeMaskI | vir::VirTypeMaskF, PTR, ANY, IMM,
      0, vir::VirEffectR | vir::VirEffectW),
    R(vir::Op::Hint, "hint", vir::VirFormStd, vir::VirTypeMaskV, IMM, NONE,
      NONE, 0, vir::VirEffectR | vir::VirEffectW),
    R(vir::Op::Fpcontrol, "fpcontrol", vir::VirFormNone, vir::VirTypeMaskI64,
      NONE, NONE, NONE, 0, vir::VirEffectR),
    R(vir::Op::Debugtrap, "debugtrap", vir::VirFormStd, vir::VirTypeMaskV, IMM,
      NONE, NONE, 0, vir::VirEffectR | vir::VirEffectW),
    R(vir::Op::Vsplat, "vsplat", vir::VirFormStd,
      vir::VirTypeMaskVec | vir::VirTypeMaskI16x8 | vir::VirTypeMaskWide, ELEM,
      NONE, NONE, 0, vir::VirEffectP),
    R(vir::Op::Vseries, "vseries", vir::VirFormNone, vir::VirTypeMaskVi, NONE,
      NONE, NONE, 0, vir::VirEffectP),
    R(vir::Op::Vicmp, "vicmp", vir::VirFormCc, vir::VirTypeMaskVi, T, T, NONE,
      15, vir::VirEffectP),
    R(vir::Op::Vfcmp, "vfcmp", vir::VirFormCc, vir::VirTypeMaskVi, VF, VF, NONE,
      15, vir::VirEffectP),
    R(vir::Op::Vbitsel, "vbitsel", vir::VirFormStd, vir::VirTypeMaskVec, VI, T,
      T, 0, vir::VirEffectP),
    R(vir::Op::Vs2f, "vs2f", vir::VirFormStd, vir::VirTypeMaskVf, VI, NONE,
      NONE, 0, vir::VirEffectP | vir::VirEffectF),
    R(vir::Op::Vrev, "vrev", vir::VirFormStd, vir::VirTypeMaskVec, T, NONE,
      NONE, 0, vir::VirEffectP),
    R(vir::Op::Vinsert, "vinsert", vir::VirFormStd, vir::VirTypeMaskVec, T,
      ELEM, IMM, 0, vir::VirEffectP),
    R(vir::Op::Vextract, "vextract", vir::VirFormStd,
      vir::VirTypeMaskI | vir::VirTypeMaskF, VLANES, IMM, NONE, 0,
      vir::VirEffectP),
    R(vir::Op::X86, "x86", vir::VirFormStd,
      vir::VirTypeMaskVec | vir::VirTypeMaskI | vir::VirTypeMaskWide, ANY, ANY,
      IMM, 0, vir::VirEffectP),
    /* (not pure, so it stays; it writes nothing, so loads forward past it) */
    R(vir::Op::Prefetch, "prefetch", vir::VirFormStd, vir::VirTypeMaskV, PTR,
      IMM, NONE, 0, vir::VirEffectU),
    R(vir::Op::X86Gather, "x86gather", vir::VirFormStd, vir::VirTypeMaskWide,
      ANY, PTR, IMM, 0, vir::VirEffectR | vir::VirEffectU),
    R(vir::Op::X86Dot, "x86dot", vir::VirFormStd, vir::VirTypeMaskWide, T, T,
      ANY,
      vir::VirInsnFlagDotFma | vir::VirInsnFlagDotBlend |
          vir::VirInsnFlagDotMaskBlendPs | vir::VirInsnFlagDotMaskBlendD |
          vir::VirInsnFlagDotPermi2pd,
      vir::VirEffectP),
    R(vir::Op::Vreduce, "vreduce", vir::VirFormStd, vir::VirTypeMaskI, VRED,
      NONE, NONE, 0, vir::VirEffectP),
    R(vir::Op::Br, "br", vir::VirFormBr, vir::VirTypeMaskV, BLK, NONE, EXT, 0,
      vir::VirEffectT),
    R(vir::Op::Brif, "brif", vir::VirFormStd, vir::VirTypeMaskV, I, BLK, BLK,
      vir::VirInsnFlagLikely | vir::VirInsnFlagUnlikely, vir::VirEffectT),
    R(vir::Op::Switch, "switch", vir::VirFormSwitch, vir::VirTypeMaskV, I, BLK,
      EXT, 0, vir::VirEffectT),
    R(vir::Op::Ibr, "ibr", vir::VirFormIbr, vir::VirTypeMaskV, PTR, NONE, EXT,
      0, vir::VirEffectT),
    R(vir::Op::Asmgoto, "asmgoto", vir::VirFormAsmgoto,
      vir::VirTypeMaskV | vir::VirTypeMaskAny | vir::VirTypeMaskVec |
          vir::VirTypeMaskMulti,
      TPL, EXT, EXT, 0, vir::VirEffectT | vir::VirEffectC),
    R(vir::Op::Ret, "ret", vir::VirFormRet, vir::VirTypeMaskV, NONE, NONE, EXT,
      0, vir::VirEffectT),
    R(vir::Op::Trap, "trap", vir::VirFormNone, vir::VirTypeMaskV, NONE, NONE,
      NONE, 0, vir::VirEffectT),
    /* exceptions (8.8): invoke as call, its successors after its values in extra[c] */
    R(vir::Op::Invoke, "invoke", vir::VirFormInvoke,
      vir::VirTypeMaskV | vir::VirTypeMaskAny | vir::VirTypeMaskMulti |
          vir::VirTypeMaskI64x2 | vir::VirTypeMaskWide,
      PTR, SIG, EXT,
      vir::VirInsnFlagCallNoreturn | vir::VirInsnFlagCallPure |
          vir::VirInsnFlagCallConst,
      vir::VirEffectT | vir::VirEffectC),
    R(vir::Op::Resume, "resume", vir::VirFormStd, vir::VirTypeMaskV, PTR, NONE,
      NONE, 0, vir::VirEffectT),
    R(vir::Op::Landingpad, "landingpad", vir::VirFormLandingpad,
      vir::VirTypeMaskMulti, EXT, NONE, NONE, 0, vir::VirEffectC),
    R(vir::Op::Ehtypeid, "ehtypeid", vir::VirFormSymbol, vir::VirTypeMaskI32,
      SYMREF, NONE, NONE, 0, vir::VirEffectP),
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
