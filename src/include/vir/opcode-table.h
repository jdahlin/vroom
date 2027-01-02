/*
 * The opcode table: one row per opcode, read by the printer, the parser and the verifier so that
 * the three cannot disagree (SPEC-vir.md 7.3, 8.1), and by templates at compile time
 * (doc/PLAN-vir-typed-build.md TB0).  Included by vir.h; not on its own.
 *
 * A row holds the opcode's text name, its format (how many and what kind of operands), the type
 * rule, the flags it accepts and its effects.  Adding an opcode means adding its enum value in
 * include/vir/vir.h and one row here; print.cpp, parse.cpp and verify.cpp then know it, and the
 * lowerings (arch/a64/vir, arch/x64/vir) must handle it.
 */
#ifndef VCC_VIR_OPCODE_TABLE_H
#define VCC_VIR_OPCODE_TABLE_H

namespace vir
{
namespace detail
{

inline constexpr uint16_t opcode_table_arithmetic_flags =
    vir::VirInsnFlagNsw | vir::VirInsnFlagNuw;

/* not constexpr: a call in opcode_table_make stops the compile, naming it */
void opcode_table_row_twice();
void opcode_table_row_of_target_opcode();

/* row r at its opcode's index, once; only an opcode below Op::TargetFirst has a row */
consteval void opcode_table_put(std::array<vir::OpcodeInfo, vir::op_count> &t,
                                const vir::OpcodeInfo &r)
{
    if (r.op >= vir::Op::TargetFirst)
        opcode_table_row_of_target_opcode();
    if (t[std::to_underlying(r.op)].name)
        opcode_table_row_twice();
    t[std::to_underlying(r.op)] = r;
}

#define VIR_OPCODE_ROW(op, nm, fm, tm, a, b, c, fl, ef)                        \
    vir::OpcodeInfo                                                            \
    {                                                                          \
        nm, op, fm, tm,                                                        \
            {vir::VirOperandKind##a, vir::VirOperandKind##b,                   \
             vir::VirOperandKind##c},                                          \
            fl, ef                                                             \
    }

/* the rows in any order (opcode_table_make places them) */
inline constexpr std::array opcode_rows{
    VIR_OPCODE_ROW(vir::Op::Nop, "nop", vir::VirFormNone, vir::VirTypeMaskV,
                   None, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Iconst, "iconst", vir::VirFormConst,
                   vir::VirTypeMaskI | vir::VirTypeMaskPtr, None, Imm, Imm, 0,
                   vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Fconst, "fconst", vir::VirFormConst,
                   vir::VirTypeMaskF, None, Imm, Imm, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Symaddr, "symaddr", vir::VirFormConst,
                   vir::VirTypeMaskPtr, Symref, Imm, Imm, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Slotaddr, "slotaddr", vir::VirFormConst,
                   vir::VirTypeMaskPtr, Imm, Imm, Imm, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Labeladdr, "labeladdr", vir::VirFormConst,
                   vir::VirTypeMaskPtr, Blk, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Bparam, "bparam", vir::VirFormBparam,
                   vir::VirTypeMaskAny | vir::VirTypeMaskVec |
                       vir::VirTypeMaskI16x8 | vir::VirTypeMaskWide |
                       vir::VirTypeMaskExternref,
                   None, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Param, "param", vir::VirFormParam,
                   vir::VirTypeMaskI64 | vir::VirTypeMaskF |
                       vir::VirTypeMaskPtr | vir::VirTypeMaskI64x2 |
                       vir::VirTypeMaskWide | vir::VirTypeMaskExternref,
                   Imm, Imm, None,
                   vir::VirInsnFlagNarrowByte | vir::VirInsnFlagNarrowHalf |
                       vir::VirInsnFlagMs | vir::VirInsnFlagNonnull | 0xf0,
                   vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Proj, "proj", vir::VirFormStd,
                   vir::VirTypeMaskAny | vir::VirTypeMaskVec |
                       vir::VirTypeMaskI16x8 | vir::VirTypeMaskWide |
                       vir::VirTypeMaskExternref,
                   Multi, Imm, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Add, "add", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskVi |
                       vir::VirTypeMaskI16x8,
                   T, T, None, vir::detail::opcode_table_arithmetic_flags,
                   vir::VirEffectP | vir::VirEffectUf),
    VIR_OPCODE_ROW(vir::Op::Sub, "sub", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskVi |
                       vir::VirTypeMaskI16x8,
                   T, T, None, vir::detail::opcode_table_arithmetic_flags,
                   vir::VirEffectP | vir::VirEffectUf),
    VIR_OPCODE_ROW(vir::Op::Addc, "addc", vir::VirFormStd, vir::VirTypeMaskI, T,
                   T, I, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Subb, "subb", vir::VirFormStd, vir::VirTypeMaskI, T,
                   T, I, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Carry, "carry", vir::VirFormStd,
                   vir::VirTypeMaskI32, I, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Mul, "mul", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskI16x8 |
                       vir::VirTypeMaskI32x4,
                   T, T, None, vir::detail::opcode_table_arithmetic_flags,
                   vir::VirEffectP | vir::VirEffectUf),
    VIR_OPCODE_ROW(vir::Op::Sdiv, "sdiv", vir::VirFormStd, vir::VirTypeMaskI, T,
                   T, None, vir::VirInsnFlagExact, vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::Udiv, "udiv", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskI16x8, T, T, None,
                   vir::VirInsnFlagExact, vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::Srem, "srem", vir::VirFormStd, vir::VirTypeMaskI, T,
                   T, None, 0, vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::Urem, "urem", vir::VirFormStd, vir::VirTypeMaskI, T,
                   T, None, 0, vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::And, "and", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskVi |
                       vir::VirTypeMaskI16x8,
                   T, T, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Or, "or", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskVi |
                       vir::VirTypeMaskI16x8,
                   T, T, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Xor, "xor", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskVi |
                       vir::VirTypeMaskI16x8,
                   T, T, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Shl, "shl", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskVi, T, I, None,
                   vir::detail::opcode_table_arithmetic_flags,
                   vir::VirEffectP | vir::VirEffectUf),
    VIR_OPCODE_ROW(
        vir::Op::Lshr, "lshr", vir::VirFormStd,
        vir::VirTypeMaskI | vir::VirTypeMaskI16x8 | vir::VirTypeMaskVi, T, I,
        None, vir::VirInsnFlagExact, vir::VirEffectP | vir::VirEffectUf),
    VIR_OPCODE_ROW(vir::Op::Ashr, "ashr", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskVi, T, I, None,
                   vir::VirInsnFlagExact, vir::VirEffectP | vir::VirEffectUf),
    VIR_OPCODE_ROW(vir::Op::Rotl, "rotl", vir::VirFormStd, vir::VirTypeMaskI, T,
                   T, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Crc32c64, "crc32c64", vir::VirFormStd,
                   vir::VirTypeMaskI64, I64, I64, None, 3, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Umulhi, "umulhi", vir::VirFormStd,
                   vir::VirTypeMaskI64 | vir::VirTypeMaskI16x8, T, T, None, 0,
                   vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Smulhi, "smulhi", vir::VirFormStd,
                   vir::VirTypeMaskI64, I64, I64, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Umulwide, "umulwide", vir::VirFormStd,
                   vir::VirTypeMaskMulti, I64, I64, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Neg, "neg", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskVi, T, None, None,
                   vir::detail::opcode_table_arithmetic_flags,
                   vir::VirEffectP | vir::VirEffectUf),
    VIR_OPCODE_ROW(vir::Op::Not, "not", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskVi, T, None, None, 0,
                   vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Clz, "clz", vir::VirFormStd, vir::VirTypeMaskI, T,
                   None, None, vir::VirInsnFlagNz,
                   vir::VirEffectP | vir::VirEffectUf),
    VIR_OPCODE_ROW(vir::Op::Ctz, "ctz", vir::VirFormStd, vir::VirTypeMaskI, T,
                   None, None, vir::VirInsnFlagNz,
                   vir::VirEffectP | vir::VirEffectUf),
    VIR_OPCODE_ROW(vir::Op::Popcnt, "popcnt", vir::VirFormStd,
                   vir::VirTypeMaskI, T, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Bswap, "bswap", vir::VirFormStd, vir::VirTypeMaskI,
                   T, None, None, 0, vir::VirEffectP),
    /* (what a pointer's readers are asked about: neither lets the address out) */
    VIR_OPCODE_ROW(vir::Op::Isconst, "isconst", vir::VirFormStd,
                   vir::VirTypeMaskI32, Any, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Objsize, "objsize", vir::VirFormStd,
                   vir::VirTypeMaskI64, Ptr, Imm, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Ext, "ext", vir::VirFormExt, vir::VirTypeMaskI, I,
                   None, None, 7, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Trunc, "trunc", vir::VirFormStd,
                   vir::VirTypeMaskI32, I64, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Icmp, "icmp", vir::VirFormCc, vir::VirTypeMaskI32,
                   X, X, None, 15, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Fcmp, "fcmp", vir::VirFormCc, vir::VirTypeMaskI32,
                   Fp, Fp, None, 31, vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Select, "select", vir::VirFormStd,
                   vir::VirTypeMaskAny | vir::VirTypeMaskVec |
                       vir::VirTypeMaskI16x8,
                   I, T, T, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Fadd, "fadd", vir::VirFormStd,
                   vir::VirTypeMaskF | vir::VirTypeMaskVf, T, T, None, 0,
                   vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Fsub, "fsub", vir::VirFormStd,
                   vir::VirTypeMaskF | vir::VirTypeMaskVf, T, T, None, 0,
                   vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Fmul, "fmul", vir::VirFormStd,
                   vir::VirTypeMaskF | vir::VirTypeMaskVf, T, T, None, 0,
                   vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Fdiv, "fdiv", vir::VirFormStd,
                   vir::VirTypeMaskF | vir::VirTypeMaskVf, T, T, None, 0,
                   vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Fneg, "fneg", vir::VirFormStd,
                   vir::VirTypeMaskF | vir::VirTypeMaskVf, T, None, None, 0,
                   vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Fabs, "fabs", vir::VirFormStd,
                   vir::VirTypeMaskF | vir::VirTypeMaskVf, T, None, None, 0,
                   vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Fsqrt, "fsqrt", vir::VirFormStd,
                   vir::VirTypeMaskF | vir::VirTypeMaskVf, T, None, None, 0,
                   vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Fround, "fround", vir::VirFormStd,
                   vir::VirTypeMaskF | vir::VirTypeMaskVf, T, None, None, 7,
                   vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Fma, "fma", vir::VirFormStd,
                   vir::VirTypeMaskF | vir::VirTypeMaskVf, T, T, T,
                   vir::VirInsnFlagNegp | vir::VirInsnFlagNegc |
                       vir::VirInsnFlagContracted,
                   vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Fext, "fext", vir::VirFormStd, vir::VirTypeMaskF64,
                   F32, None, None, 0, vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Ftrunc, "ftrunc", vir::VirFormStd,
                   vir::VirTypeMaskF32, F64, None, None, 0,
                   vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Hext, "hext", vir::VirFormStd, vir::VirTypeMaskF,
                   I32, None, None, 0, vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Htrunc, "htrunc", vir::VirFormStd,
                   vir::VirTypeMaskI32, F, None, None, 0,
                   vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::S2f, "s2f", vir::VirFormStd, vir::VirTypeMaskF, I,
                   None, None, 0, vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::U2f, "u2f", vir::VirFormStd, vir::VirTypeMaskF, I,
                   None, None, 0, vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::F2s, "f2s", vir::VirFormStd, vir::VirTypeMaskI, F,
                   None, None, 0, vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::F2u, "f2u", vir::VirFormStd, vir::VirTypeMaskI, F,
                   None, None, 0, vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::Bitcast, "bitcast", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskF | vir::VirTypeMaskVec |
                       vir::VirTypeMaskI16x8,
                   Bitc, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Ptradd, "ptradd", vir::VirFormStd,
                   vir::VirTypeMaskPtr, Ptr, I64, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Psub, "psub", vir::VirFormStd, vir::VirTypeMaskI64,
                   Ptr, Ptr, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::P2i, "p2i", vir::VirFormStd, vir::VirTypeMaskI64,
                   Ptr, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::I2p, "i2p", vir::VirFormStd, vir::VirTypeMaskPtr,
                   I64, None, None, vir::VirInsnFlagExposed, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Load, "load", vir::VirFormLoad,
                   vir::VirTypeMaskAny | vir::VirTypeMaskVec |
                       vir::VirTypeMaskI16x8 | vir::VirTypeMaskWide |
                       vir::VirTypeMaskExternref,
                   Ptr, Imm, Imm, 0x1f7, vir::VirEffectR | vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::Store, "store", vir::VirFormStore,
                   vir::VirTypeMaskV, Ptr, Any, Imm, 0x1f3,
                   vir::VirEffectW | vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::Memcpy, "memcpy", vir::VirFormMemcpy,
                   vir::VirTypeMaskV, Ptr, Ptr, Constv, 0x1ff0,
                   vir::VirEffectR | vir::VirEffectW | vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::Memset, "memset", vir::VirFormMemcpy,
                   vir::VirTypeMaskV, Ptr, I32, Constv, 0x0f0,
                   vir::VirEffectW | vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::Aload, "aload", vir::VirFormAtom, vir::VirTypeMaskI,
                   Ptr, None, None, 0x1f3 | vir::VirInsnFlagRelaxed,
                   vir::VirEffectR | vir::VirEffectU | vir::VirEffectA),
    VIR_OPCODE_ROW(vir::Op::Astore, "astore", vir::VirFormAtom,
                   vir::VirTypeMaskV, Ptr, I, None,
                   0x1f3 | vir::VirInsnFlagRelaxed | vir::VirInsnFlagRelease,
                   vir::VirEffectW | vir::VirEffectU | vir::VirEffectA),
    VIR_OPCODE_ROW(vir::Op::Axchg, "axchg", vir::VirFormAtom, vir::VirTypeMaskI,
                   Ptr, T, None, 0x1f3,
                   vir::VirEffectR | vir::VirEffectW | vir::VirEffectU |
                       vir::VirEffectA),
    VIR_OPCODE_ROW(vir::Op::Axadd, "axadd", vir::VirFormAtom, vir::VirTypeMaskI,
                   Ptr, T, None, 0x1f3,
                   vir::VirEffectR | vir::VirEffectW | vir::VirEffectU |
                       vir::VirEffectA),
    VIR_OPCODE_ROW(vir::Op::Acas, "acas", vir::VirFormAtom, vir::VirTypeMaskI,
                   Ptr, T, T, 0x1f3,
                   vir::VirEffectR | vir::VirEffectW | vir::VirEffectU |
                       vir::VirEffectA),
    VIR_OPCODE_ROW(vir::Op::Afence, "afence", vir::VirFormNone,
                   vir::VirTypeMaskV, None, None, None, 0, vir::VirEffectA),
    VIR_OPCODE_ROW(vir::Op::Call, "call", vir::VirFormCall,
                   vir::VirTypeMaskV | vir::VirTypeMaskAny |
                       vir::VirTypeMaskMulti | vir::VirTypeMaskI64x2 |
                       vir::VirTypeMaskWide | vir::VirTypeMaskExternref,
                   Ptr, Sig, Ext,
                   vir::VirInsnFlagCallNoreturn | vir::VirInsnFlagCallPure |
                       vir::VirInsnFlagCallConst |
                       vir::VirInsnFlagCallMusttail |
                       vir::VirInsnFlagCallAllocation,
                   vir::VirEffectC),
    VIR_OPCODE_ROW(vir::Op::VaStart, "va_start", vir::VirFormStd,
                   vir::VirTypeMaskV, Ptr, None, None, 0, vir::VirEffectW),
    VIR_OPCODE_ROW(vir::Op::VaArg, "va_arg", vir::VirFormVaarg,
                   vir::VirTypeMaskPtr, Ptr, Grp, None, 0,
                   vir::VirEffectR | vir::VirEffectW | vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::Tlsaddr, "tlsaddr", vir::VirFormTls,
                   vir::VirTypeMaskPtr, Symref, Imm, None, 0, vir::VirEffectR),
    VIR_OPCODE_ROW(vir::Op::Asm, "asm", vir::VirFormAsm,
                   vir::VirTypeMaskV | vir::VirTypeMaskAny |
                       vir::VirTypeMaskVec | vir::VirTypeMaskI16x8 |
                       vir::VirTypeMaskI64x4 | vir::VirTypeMaskMulti,
                   Tpl, Ext, None, 0, vir::VirEffectC),
    VIR_OPCODE_ROW(vir::Op::Barrier, "barrier", vir::VirFormNone,
                   vir::VirTypeMaskV, None, None, None,
                   7, /* vir::BarrierKind */
                   vir::VirEffectR | vir::VirEffectW),
    VIR_OPCODE_ROW(vir::Op::Frameaddr, "frameaddr", vir::VirFormStd,
                   vir::VirTypeMaskPtr, Imm, None, None, 0, vir::VirEffectR),
    VIR_OPCODE_ROW(vir::Op::Retaddr, "retaddr", vir::VirFormStd,
                   vir::VirTypeMaskPtr, Imm, None, None, 0, vir::VirEffectR),
    /* the stack pointer moves: ordered against each other and every memory access */
    VIR_OPCODE_ROW(vir::Op::Alloca, "alloca", vir::VirFormStd,
                   vir::VirTypeMaskPtr, I64, None, None, 0,
                   vir::VirEffectR | vir::VirEffectW),
    VIR_OPCODE_ROW(vir::Op::Stacksave, "stacksave", vir::VirFormStd,
                   vir::VirTypeMaskPtr, None, None, None, 0,
                   vir::VirEffectR | vir::VirEffectW),
    VIR_OPCODE_ROW(vir::Op::Stackrestore, "stackrestore", vir::VirFormStd,
                   vir::VirTypeMaskV, Ptr, None, None, 0,
                   vir::VirEffectR | vir::VirEffectW),
    VIR_OPCODE_ROW(vir::Op::Setjmp, "setjmp", vir::VirFormStd,
                   vir::VirTypeMaskI32, Ptr, None, None, 0, vir::VirEffectC),
    VIR_OPCODE_ROW(vir::Op::Longjmp, "longjmp", vir::VirFormStd,
                   vir::VirTypeMaskV, Ptr, None, None, 0, vir::VirEffectT),
    VIR_OPCODE_ROW(vir::Op::X87, "x87", vir::VirFormStd,
                   vir::VirTypeMaskV | vir::VirTypeMaskI | vir::VirTypeMaskF,
                   Ptr, Any, Imm, 0, vir::VirEffectR | vir::VirEffectW),
    VIR_OPCODE_ROW(vir::Op::Hint, "hint", vir::VirFormStd, vir::VirTypeMaskV,
                   Imm, None, None, 0, vir::VirEffectR | vir::VirEffectW),
    VIR_OPCODE_ROW(vir::Op::Fpcontrol, "fpcontrol", vir::VirFormNone,
                   vir::VirTypeMaskI64, None, None, None, 0, vir::VirEffectR),
    VIR_OPCODE_ROW(vir::Op::Debugtrap, "debugtrap", vir::VirFormStd,
                   vir::VirTypeMaskV, Imm, None, None, 0,
                   vir::VirEffectR | vir::VirEffectW),
    VIR_OPCODE_ROW(vir::Op::Vsplat, "vsplat", vir::VirFormStd,
                   vir::VirTypeMaskVec | vir::VirTypeMaskI16x8 |
                       vir::VirTypeMaskWide,
                   Elem, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vshuffle, "vshuffle", vir::VirFormVshuffle,
                   vir::VirTypeMaskVec, T, T, Imm, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vconst, "vconst", vir::VirFormVconst,
                   vir::VirTypeMaskVec | vir::VirTypeMaskWide, Imm, None, None,
                   0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Data, "data", vir::VirFormData, vir::VirTypeMaskPtr,
                   Ext, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vseries, "vseries", vir::VirFormNone,
                   vir::VirTypeMaskVi, None, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vicmp, "vicmp", vir::VirFormCc,
                   vir::VirTypeMaskVi | vir::VirTypeMaskI16x8, T, T, None, 15,
                   vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vfcmp, "vfcmp", vir::VirFormCc, vir::VirTypeMaskVi,
                   Vf, Vf, None, 15, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vbitsel, "vbitsel", vir::VirFormStd,
                   vir::VirTypeMaskVec | vir::VirTypeMaskWide, Vi, T, T, 0,
                   vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vs2f, "vs2f", vir::VirFormStd, vir::VirTypeMaskVf,
                   Vi, None, None, 0, vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Vf2s, "vf2s", vir::VirFormStd,
                   vir::VirTypeMaskI32x4, Vf, None, None, 0, vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::Vwiden, "vwiden", vir::VirFormStd,
                   vir::VirTypeMaskI16x8, F64, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vnarrow, "vnarrow", vir::VirFormStd,
                   vir::VirTypeMaskF64, I16x8, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vrev, "vrev", vir::VirFormStd, vir::VirTypeMaskVec,
                   T, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vinsert, "vinsert", vir::VirFormStd,
                   vir::VirTypeMaskVec, T, Elem, Imm, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vextract, "vextract", vir::VirFormStd,
                   vir::VirTypeMaskI | vir::VirTypeMaskF, Vlanes, Imm, None, 0,
                   vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vjoin, "vjoin", vir::VirFormStd,
                   vir::VirTypeMaskWide, Vnarrow, Vnarrow, None, 0,
                   vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vhalf, "vhalf", vir::VirFormStd,
                   vir::VirTypeMaskVec | vir::VirTypeMaskI16x8 |
                       vir::VirTypeMaskI64x4,
                   Vwide, Imm, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Fmin, "fmin", vir::VirFormStd,
                   vir::VirTypeMaskF | vir::VirTypeMaskVf, T, T, None,
                   vir::VirInsnFlagNumber, vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::Fmax, "fmax", vir::VirFormStd,
                   vir::VirTypeMaskF | vir::VirTypeMaskVf, T, T, None,
                   vir::VirInsnFlagNumber, vir::VirEffectP | vir::VirEffectF),
    VIR_OPCODE_ROW(vir::Op::X86, "x86", vir::VirFormStd,
                   vir::VirTypeMaskVec | vir::VirTypeMaskI |
                       vir::VirTypeMaskI16x8 | vir::VirTypeMaskWide,
                   Any, Any, Imm, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Neon, "neon", vir::VirFormStd,
                   vir::VirTypeMaskVec | vir::VirTypeMaskI16x8 |
                       vir::VirTypeMaskF,
                   Any, Any, Imm, vir::VirInsnFlagInto, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Neoninto, "neoninto", vir::VirFormStd,
                   vir::VirTypeMaskVec | vir::VirTypeMaskI16x8 |
                       vir::VirTypeMaskF,
                   T, Any, Any, 0xffff, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Wasm, "wasm", vir::VirFormStd,
                   vir::VirTypeMaskVec | vir::VirTypeMaskI | vir::VirTypeMaskF |
                       vir::VirTypeMaskI16x8 | vir::VirTypeMaskExternref,
                   Any, Any, Imm, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Wasmeffect, "wasmeffect", vir::VirFormStd,
                   vir::VirTypeMaskVec | vir::VirTypeMaskI | vir::VirTypeMaskF |
                       vir::VirTypeMaskI16x8,
                   Any, Any, Any, 0xff,
                   vir::VirEffectR | vir::VirEffectW | vir::VirEffectU),
    /* (not pure, so it stays; it writes nothing, so loads forward past it) */
    VIR_OPCODE_ROW(vir::Op::Prefetch, "prefetch", vir::VirFormStd,
                   vir::VirTypeMaskV, Ptr, Imm, None, 0, vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::X86Gather, "x86gather", vir::VirFormStd,
                   vir::VirTypeMaskWide, Any, Ptr, None,
                   vir::VirInsnFlagGatherScale | vir::VirInsnFlagGatherQwords |
                       vir::VirInsnFlagGatherFloats,
                   vir::VirEffectR | vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::X86GatherMask, "x86gathermask", vir::VirFormStd,
                   vir::VirTypeMaskWide, Any, Ptr, T,
                   vir::VirInsnFlagGatherScale | vir::VirInsnFlagGatherQwords |
                       vir::VirInsnFlagGatherFloats,
                   vir::VirEffectR | vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::X86MaskLoad, "x86maskload", vir::VirFormStd,
                   vir::VirTypeMaskVec | vir::VirTypeMaskWide, Ptr, T, I,
                   vir::VirInsnFlagDotLanes | vir::VirInsnFlagDotExpand,
                   vir::VirEffectR | vir::VirEffectU),
    VIR_OPCODE_ROW(vir::Op::X86MaskStore, "x86maskstore", vir::VirFormStd,
                   vir::VirTypeMaskV, Ptr, Any, I,
                   vir::VirInsnFlagDotLanes | vir::VirInsnFlagDotCompress,
                   vir::VirEffectW | vir::VirEffectU),
    VIR_OPCODE_ROW(
        vir::Op::X86Dot, "x86dot", vir::VirFormStd, vir::VirTypeMaskWide, T, T,
        Any,
        vir::VirInsnFlagDotFma | vir::VirInsnFlagDotBlend |
            vir::VirInsnFlagDotMaskBlendPs | vir::VirInsnFlagDotMaskBlendD |
            vir::VirInsnFlagDotPermi2pd | vir::VirInsnFlagDotPermi2d |
            vir::VirInsnFlagDotBlendPd | vir::VirInsnFlagDotTernary | 0xff00,
        vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Vreduce, "vreduce", vir::VirFormStd,
                   vir::VirTypeMaskI, Vred, None, None, 0, vir::VirEffectP),
    VIR_OPCODE_ROW(vir::Op::Br, "br", vir::VirFormBr, vir::VirTypeMaskV, Blk,
                   None, Ext, vir::VirInsnFlagFinite, vir::VirEffectT),
    VIR_OPCODE_ROW(vir::Op::Brif, "brif", vir::VirFormStd, vir::VirTypeMaskV, I,
                   Blk, Blk, vir::VirInsnFlagLikely | vir::VirInsnFlagUnlikely,
                   vir::VirEffectT),
    VIR_OPCODE_ROW(vir::Op::Switch, "switch", vir::VirFormSwitch,
                   vir::VirTypeMaskV, I, Blk, Ext, 0, vir::VirEffectT),
    VIR_OPCODE_ROW(vir::Op::Ibr, "ibr", vir::VirFormIbr, vir::VirTypeMaskV, Ptr,
                   None, Ext, 0, vir::VirEffectT),
    VIR_OPCODE_ROW(vir::Op::Asmgoto, "asmgoto", vir::VirFormAsmgoto,
                   vir::VirTypeMaskV | vir::VirTypeMaskAny |
                       vir::VirTypeMaskVec | vir::VirTypeMaskMulti,
                   Tpl, Ext, Ext, 0, vir::VirEffectT | vir::VirEffectC),
    VIR_OPCODE_ROW(vir::Op::Ret, "ret", vir::VirFormRet, vir::VirTypeMaskV,
                   None, None, Ext,
                   vir::VirInsnFlagNarrowByte | vir::VirInsnFlagNarrowHalf,
                   vir::VirEffectT),
    VIR_OPCODE_ROW(vir::Op::Trap, "trap", vir::VirFormNone, vir::VirTypeMaskV,
                   None, None, None, vir::VirInsnFlagUnreachable,
                   vir::VirEffectT),
    /* exceptions (8.8): invoke as call, its successors after its values in extra[c] */
    VIR_OPCODE_ROW(
        vir::Op::Invoke, "invoke", vir::VirFormInvoke,
        vir::VirTypeMaskV | vir::VirTypeMaskAny | vir::VirTypeMaskMulti |
            vir::VirTypeMaskI64x2 | vir::VirTypeMaskWide,
        Ptr, Sig, Ext,
        vir::VirInsnFlagCallNoreturn | vir::VirInsnFlagCallPure |
            vir::VirInsnFlagCallConst | vir::VirInsnFlagCallAllocation,
        vir::VirEffectT | vir::VirEffectC),
    VIR_OPCODE_ROW(vir::Op::Resume, "resume", vir::VirFormStd,
                   vir::VirTypeMaskV, Ptr, None, None, 0, vir::VirEffectT),
    VIR_OPCODE_ROW(vir::Op::Unwind, "unwind", vir::VirFormStd,
                   vir::VirTypeMaskV, Ptr, I32, None, 0, vir::VirEffectT),
    VIR_OPCODE_ROW(vir::Op::Suspend, "suspend", vir::VirFormSuspend,
                   vir::VirTypeMaskV, Blk, None, None, 0,
                   vir::VirEffectT | vir::VirEffectC),
    VIR_OPCODE_ROW(vir::Op::Landingpad, "landingpad", vir::VirFormLandingpad,
                   vir::VirTypeMaskMulti, Ext, None, None, 0, vir::VirEffectC),
    VIR_OPCODE_ROW(vir::Op::Ehtypeid, "ehtypeid", vir::VirFormSymbol,
                   vir::VirTypeMaskI32, Symref, None, None, 0, vir::VirEffectP),
};

#undef VIR_OPCODE_ROW

consteval std::array<vir::OpcodeInfo, vir::op_count> opcode_table_make()
{
    std::array<vir::OpcodeInfo, vir::op_count> t{};
    for (const vir::OpcodeInfo &r : opcode_rows)
        opcode_table_put(t, r);
    return t;
}

} // namespace detail

/* indexed by opcode; a row with no name is not an opcode (target opcodes, gaps) */
inline constexpr std::array<vir::OpcodeInfo, vir::op_count> opcode_table =
    vir::detail::opcode_table_make();

} // namespace vir
#endif
