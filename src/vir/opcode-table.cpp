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
    (VIR_INSN_FLAG_NSW | VIR_INSN_FLAG_NUW)

const vir_opcode_info vir_opcode_table[256] = {
    R(VIR_OP_NOP, "nop", VIR_FORM_NONE, VIR_TYPE_MASK_V, NONE, NONE, NONE, 0,
      VIR_EFFECT_P),
    R(VIR_OP_ICONST, "iconst", VIR_FORM_CONST,
      VIR_TYPE_MASK_I | VIR_TYPE_MASK_PTR, NONE, IMM, IMM, 0, VIR_EFFECT_P),
    R(VIR_OP_FCONST, "fconst", VIR_FORM_CONST, VIR_TYPE_MASK_F, NONE, IMM, IMM,
      0, VIR_EFFECT_P),
    R(VIR_OP_SYMADDR, "symaddr", VIR_FORM_CONST, VIR_TYPE_MASK_PTR, SYMREF, IMM,
      IMM, 0, VIR_EFFECT_P),
    R(VIR_OP_SLOTADDR, "slotaddr", VIR_FORM_CONST, VIR_TYPE_MASK_PTR, IMM, IMM,
      IMM, 0, VIR_EFFECT_P),
    R(VIR_OP_LABELADDR, "labeladdr", VIR_FORM_CONST, VIR_TYPE_MASK_PTR, BLK,
      NONE, NONE, 0, VIR_EFFECT_P),
    R(VIR_OP_BPARAM, "bparam", VIR_FORM_BPARAM,
      VIR_TYPE_MASK_ANY | VIR_TYPE_MASK_VEC | VIR_TYPE_MASK_WIDE, NONE, NONE,
      NONE, 0, VIR_EFFECT_P),
    R(VIR_OP_PARAM, "param", VIR_FORM_PARAM,
      VIR_TYPE_MASK_I64 | VIR_TYPE_MASK_F | VIR_TYPE_MASK_PTR, IMM, IMM, NONE,
      0, VIR_EFFECT_P),
    R(VIR_OP_PROJ, "proj", VIR_FORM_STD, VIR_TYPE_MASK_ANY, MULTI, IMM, NONE, 0,
      VIR_EFFECT_P),
    R(VIR_OP_ADD, "add", VIR_FORM_STD,
      VIR_TYPE_MASK_I | VIR_TYPE_MASK_VI | VIR_TYPE_MASK_I16X8, T, T, NONE,
      VIR_OPCODE_TABLE_ARITHMETIC_FLAGS, VIR_EFFECT_P | VIR_EFFECT_UF),
    R(VIR_OP_SUB, "sub", VIR_FORM_STD,
      VIR_TYPE_MASK_I | VIR_TYPE_MASK_VI | VIR_TYPE_MASK_I16X8, T, T, NONE,
      VIR_OPCODE_TABLE_ARITHMETIC_FLAGS, VIR_EFFECT_P | VIR_EFFECT_UF),
    R(VIR_OP_MUL, "mul", VIR_FORM_STD, VIR_TYPE_MASK_I | VIR_TYPE_MASK_I32X4, T,
      T, NONE, VIR_OPCODE_TABLE_ARITHMETIC_FLAGS, VIR_EFFECT_P | VIR_EFFECT_UF),
    R(VIR_OP_SDIV, "sdiv", VIR_FORM_STD, VIR_TYPE_MASK_I, T, T, NONE,
      VIR_INSN_FLAG_EXACT, VIR_EFFECT_U),
    R(VIR_OP_UDIV, "udiv", VIR_FORM_STD, VIR_TYPE_MASK_I, T, T, NONE,
      VIR_INSN_FLAG_EXACT, VIR_EFFECT_U),
    R(VIR_OP_SREM, "srem", VIR_FORM_STD, VIR_TYPE_MASK_I, T, T, NONE, 0,
      VIR_EFFECT_U),
    R(VIR_OP_UREM, "urem", VIR_FORM_STD, VIR_TYPE_MASK_I, T, T, NONE, 0,
      VIR_EFFECT_U),
    R(VIR_OP_AND, "and", VIR_FORM_STD,
      VIR_TYPE_MASK_I | VIR_TYPE_MASK_VI | VIR_TYPE_MASK_I16X8, T, T, NONE, 0,
      VIR_EFFECT_P),
    R(VIR_OP_OR, "or", VIR_FORM_STD,
      VIR_TYPE_MASK_I | VIR_TYPE_MASK_VI | VIR_TYPE_MASK_I16X8, T, T, NONE, 0,
      VIR_EFFECT_P),
    R(VIR_OP_XOR, "xor", VIR_FORM_STD,
      VIR_TYPE_MASK_I | VIR_TYPE_MASK_VI | VIR_TYPE_MASK_I16X8, T, T, NONE, 0,
      VIR_EFFECT_P),
    R(VIR_OP_SHL, "shl", VIR_FORM_STD, VIR_TYPE_MASK_I, T, T, NONE,
      VIR_OPCODE_TABLE_ARITHMETIC_FLAGS, VIR_EFFECT_P | VIR_EFFECT_UF),
    R(VIR_OP_LSHR, "lshr", VIR_FORM_STD, VIR_TYPE_MASK_I, T, T, NONE,
      VIR_INSN_FLAG_EXACT, VIR_EFFECT_P | VIR_EFFECT_UF),
    R(VIR_OP_ASHR, "ashr", VIR_FORM_STD, VIR_TYPE_MASK_I, T, T, NONE,
      VIR_INSN_FLAG_EXACT, VIR_EFFECT_P | VIR_EFFECT_UF),
    R(VIR_OP_CRC32C64, "crc32c64", VIR_FORM_STD, VIR_TYPE_MASK_I64, I64, I64,
      NONE, 0, VIR_EFFECT_P),
    R(VIR_OP_UMULHI, "umulhi", VIR_FORM_STD, VIR_TYPE_MASK_I64, I64, I64, NONE,
      0, VIR_EFFECT_P),
    R(VIR_OP_SMULHI, "smulhi", VIR_FORM_STD, VIR_TYPE_MASK_I64, I64, I64, NONE,
      0, VIR_EFFECT_P),
    R(VIR_OP_NEG, "neg", VIR_FORM_STD, VIR_TYPE_MASK_I | VIR_TYPE_MASK_VI, T,
      NONE, NONE, VIR_OPCODE_TABLE_ARITHMETIC_FLAGS,
      VIR_EFFECT_P | VIR_EFFECT_UF),
    R(VIR_OP_NOT, "not", VIR_FORM_STD, VIR_TYPE_MASK_I | VIR_TYPE_MASK_VI, T,
      NONE, NONE, 0, VIR_EFFECT_P),
    R(VIR_OP_CLZ, "clz", VIR_FORM_STD, VIR_TYPE_MASK_I, T, NONE, NONE,
      VIR_INSN_FLAG_NZ, VIR_EFFECT_P | VIR_EFFECT_UF),
    R(VIR_OP_CTZ, "ctz", VIR_FORM_STD, VIR_TYPE_MASK_I, T, NONE, NONE,
      VIR_INSN_FLAG_NZ, VIR_EFFECT_P | VIR_EFFECT_UF),
    R(VIR_OP_POPCNT, "popcnt", VIR_FORM_STD, VIR_TYPE_MASK_I, T, NONE, NONE, 0,
      VIR_EFFECT_P),
    R(VIR_OP_BSWAP, "bswap", VIR_FORM_STD, VIR_TYPE_MASK_I, T, NONE, NONE, 0,
      VIR_EFFECT_P),
    R(VIR_OP_EXT, "ext", VIR_FORM_EXT, VIR_TYPE_MASK_I, I, NONE, NONE, 7,
      VIR_EFFECT_P),
    R(VIR_OP_TRUNC, "trunc", VIR_FORM_STD, VIR_TYPE_MASK_I32, I64, NONE, NONE,
      0, VIR_EFFECT_P),
    R(VIR_OP_ICMP, "icmp", VIR_FORM_CC, VIR_TYPE_MASK_I32, X, X, NONE, 15,
      VIR_EFFECT_P),
    R(VIR_OP_FCMP, "fcmp", VIR_FORM_CC, VIR_TYPE_MASK_I32, FP, FP, NONE, 15,
      VIR_EFFECT_P),
    R(VIR_OP_SELECT, "select", VIR_FORM_STD,
      VIR_TYPE_MASK_ANY | VIR_TYPE_MASK_VEC, I, T, T, 0, VIR_EFFECT_P),
    R(VIR_OP_FADD, "fadd", VIR_FORM_STD, VIR_TYPE_MASK_F | VIR_TYPE_MASK_VF, T,
      T, NONE, 0, VIR_EFFECT_P | VIR_EFFECT_F),
    R(VIR_OP_FSUB, "fsub", VIR_FORM_STD, VIR_TYPE_MASK_F | VIR_TYPE_MASK_VF, T,
      T, NONE, 0, VIR_EFFECT_P | VIR_EFFECT_F),
    R(VIR_OP_FMUL, "fmul", VIR_FORM_STD, VIR_TYPE_MASK_F | VIR_TYPE_MASK_VF, T,
      T, NONE, 0, VIR_EFFECT_P | VIR_EFFECT_F),
    R(VIR_OP_FDIV, "fdiv", VIR_FORM_STD, VIR_TYPE_MASK_F | VIR_TYPE_MASK_VF, T,
      T, NONE, 0, VIR_EFFECT_P | VIR_EFFECT_F),
    R(VIR_OP_FNEG, "fneg", VIR_FORM_STD, VIR_TYPE_MASK_F | VIR_TYPE_MASK_VF, T,
      NONE, NONE, 0, VIR_EFFECT_P),
    R(VIR_OP_FABS, "fabs", VIR_FORM_STD, VIR_TYPE_MASK_F | VIR_TYPE_MASK_VF, T,
      NONE, NONE, 0, VIR_EFFECT_P),
    R(VIR_OP_FSQRT, "fsqrt", VIR_FORM_STD, VIR_TYPE_MASK_F | VIR_TYPE_MASK_VF,
      T, NONE, NONE, 0, VIR_EFFECT_P | VIR_EFFECT_F),
    R(VIR_OP_FMA, "fma", VIR_FORM_STD, VIR_TYPE_MASK_F | VIR_TYPE_MASK_VF, T, T,
      T, VIR_INSN_FLAG_NEGP | VIR_INSN_FLAG_NEGC, VIR_EFFECT_P | VIR_EFFECT_F),
    R(VIR_OP_FEXT, "fext", VIR_FORM_STD, VIR_TYPE_MASK_F64, F32, NONE, NONE, 0,
      VIR_EFFECT_P | VIR_EFFECT_F),
    R(VIR_OP_FTRUNC, "ftrunc", VIR_FORM_STD, VIR_TYPE_MASK_F32, F64, NONE, NONE,
      0, VIR_EFFECT_P | VIR_EFFECT_F),
    R(VIR_OP_S2F, "s2f", VIR_FORM_STD, VIR_TYPE_MASK_F, I, NONE, NONE, 0,
      VIR_EFFECT_P | VIR_EFFECT_F),
    R(VIR_OP_U2F, "u2f", VIR_FORM_STD, VIR_TYPE_MASK_F, I, NONE, NONE, 0,
      VIR_EFFECT_P | VIR_EFFECT_F),
    R(VIR_OP_F2S, "f2s", VIR_FORM_STD, VIR_TYPE_MASK_I, F, NONE, NONE, 0,
      VIR_EFFECT_U),
    R(VIR_OP_F2U, "f2u", VIR_FORM_STD, VIR_TYPE_MASK_I, F, NONE, NONE, 0,
      VIR_EFFECT_U),
    R(VIR_OP_BITCAST, "bitcast", VIR_FORM_STD,
      VIR_TYPE_MASK_I | VIR_TYPE_MASK_F | VIR_TYPE_MASK_VEC |
          VIR_TYPE_MASK_I16X8,
      BITC, NONE, NONE, 0, VIR_EFFECT_P),
    R(VIR_OP_PTRADD, "ptradd", VIR_FORM_STD, VIR_TYPE_MASK_PTR, PTR, I64, NONE,
      0, VIR_EFFECT_P),
    R(VIR_OP_PSUB, "psub", VIR_FORM_STD, VIR_TYPE_MASK_I64, PTR, PTR, NONE, 0,
      VIR_EFFECT_P),
    R(VIR_OP_P2I, "p2i", VIR_FORM_STD, VIR_TYPE_MASK_I64, PTR, NONE, NONE, 0,
      VIR_EFFECT_P),
    R(VIR_OP_I2P, "i2p", VIR_FORM_STD, VIR_TYPE_MASK_PTR, I64, NONE, NONE, 0,
      VIR_EFFECT_P),
    R(VIR_OP_LOAD, "load", VIR_FORM_LOAD,
      VIR_TYPE_MASK_ANY | VIR_TYPE_MASK_VEC | VIR_TYPE_MASK_I16X8 |
          VIR_TYPE_MASK_WIDE,
      PTR, IMM, NONE, 0x1f7, VIR_EFFECT_R | VIR_EFFECT_U),
    R(VIR_OP_STORE, "store", VIR_FORM_STORE, VIR_TYPE_MASK_V, PTR, ANY, IMM,
      0x1f3, VIR_EFFECT_W | VIR_EFFECT_U),
    R(VIR_OP_MEMCPY, "memcpy", VIR_FORM_MEMCPY, VIR_TYPE_MASK_V, PTR, PTR,
      CONSTV, 0xff0, VIR_EFFECT_R | VIR_EFFECT_W | VIR_EFFECT_U),
    R(VIR_OP_MEMSET, "memset", VIR_FORM_MEMCPY, VIR_TYPE_MASK_V, PTR, I32,
      CONSTV, 0x0f0, VIR_EFFECT_W | VIR_EFFECT_U),
    R(VIR_OP_ALOAD, "aload", VIR_FORM_ATOM, VIR_TYPE_MASK_I, PTR, NONE, NONE,
      0x1f3, VIR_EFFECT_R | VIR_EFFECT_U | VIR_EFFECT_A),
    R(VIR_OP_ASTORE, "astore", VIR_FORM_ATOM, VIR_TYPE_MASK_V, PTR, I, NONE,
      0x1f3, VIR_EFFECT_W | VIR_EFFECT_U | VIR_EFFECT_A),
    R(VIR_OP_AXCHG, "axchg", VIR_FORM_ATOM, VIR_TYPE_MASK_I, PTR, T, NONE,
      0x1f3, VIR_EFFECT_R | VIR_EFFECT_W | VIR_EFFECT_U | VIR_EFFECT_A),
    R(VIR_OP_AXADD, "axadd", VIR_FORM_ATOM, VIR_TYPE_MASK_I, PTR, T, NONE,
      0x1f3, VIR_EFFECT_R | VIR_EFFECT_W | VIR_EFFECT_U | VIR_EFFECT_A),
    R(VIR_OP_ACAS, "acas", VIR_FORM_ATOM, VIR_TYPE_MASK_I, PTR, T, T, 0x1f3,
      VIR_EFFECT_R | VIR_EFFECT_W | VIR_EFFECT_U | VIR_EFFECT_A),
    R(VIR_OP_AFENCE, "afence", VIR_FORM_NONE, VIR_TYPE_MASK_V, NONE, NONE, NONE,
      0, VIR_EFFECT_A),
    R(VIR_OP_CALL, "call", VIR_FORM_CALL,
      VIR_TYPE_MASK_V | VIR_TYPE_MASK_ANY | VIR_TYPE_MASK_MULTI, PTR, SIG, EXT,
      VIR_INSN_FLAG_CALL_NORETURN | VIR_INSN_FLAG_CALL_PURE |
          VIR_INSN_FLAG_CALL_CONST | VIR_INSN_FLAG_CALL_MUSTTAIL,
      VIR_EFFECT_C),
    R(VIR_OP_VA_START, "va_start", VIR_FORM_STD, VIR_TYPE_MASK_V, PTR, NONE,
      NONE, 0, VIR_EFFECT_W),
    R(VIR_OP_VA_ARG, "va_arg", VIR_FORM_VAARG, VIR_TYPE_MASK_PTR, PTR, GRP,
      NONE, 0, VIR_EFFECT_R | VIR_EFFECT_W | VIR_EFFECT_U),
    R(VIR_OP_TLSADDR, "tlsaddr", VIR_FORM_TLS, VIR_TYPE_MASK_PTR, SYMREF, IMM,
      NONE, 0, VIR_EFFECT_R),
    R(VIR_OP_ASM, "asm", VIR_FORM_ASM,
      VIR_TYPE_MASK_V | VIR_TYPE_MASK_ANY | VIR_TYPE_MASK_MULTI, TPL, EXT, NONE,
      0, VIR_EFFECT_C),
    R(VIR_OP_BARRIER, "barrier", VIR_FORM_NONE, VIR_TYPE_MASK_V, NONE, NONE,
      NONE, 0, VIR_EFFECT_R | VIR_EFFECT_W),
    R(VIR_OP_FRAMEADDR, "frameaddr", VIR_FORM_STD, VIR_TYPE_MASK_PTR, IMM, NONE,
      NONE, 0, VIR_EFFECT_R),
    R(VIR_OP_RETADDR, "retaddr", VIR_FORM_STD, VIR_TYPE_MASK_PTR, IMM, NONE,
      NONE, 0, VIR_EFFECT_R),
    R(VIR_OP_VSPLAT, "vsplat", VIR_FORM_STD,
      VIR_TYPE_MASK_VEC | VIR_TYPE_MASK_I16X8 | VIR_TYPE_MASK_WIDE, ELEM, NONE,
      NONE, 0, VIR_EFFECT_P),
    R(VIR_OP_VSERIES, "vseries", VIR_FORM_NONE, VIR_TYPE_MASK_VI, NONE, NONE,
      NONE, 0, VIR_EFFECT_P),
    R(VIR_OP_VICMP, "vicmp", VIR_FORM_CC, VIR_TYPE_MASK_VI, T, T, NONE, 15,
      VIR_EFFECT_P),
    R(VIR_OP_VFCMP, "vfcmp", VIR_FORM_CC, VIR_TYPE_MASK_VI, VF, VF, NONE, 15,
      VIR_EFFECT_P),
    R(VIR_OP_VBITSEL, "vbitsel", VIR_FORM_STD, VIR_TYPE_MASK_VEC, VI, T, T, 0,
      VIR_EFFECT_P),
    R(VIR_OP_VS2F, "vs2f", VIR_FORM_STD, VIR_TYPE_MASK_VF, VI, NONE, NONE, 0,
      VIR_EFFECT_P | VIR_EFFECT_F),
    R(VIR_OP_VREV, "vrev", VIR_FORM_STD, VIR_TYPE_MASK_VEC, T, NONE, NONE, 0,
      VIR_EFFECT_P),
    R(VIR_OP_VINSERT, "vinsert", VIR_FORM_STD, VIR_TYPE_MASK_VEC, T, ELEM, IMM,
      0, VIR_EFFECT_P),
    R(VIR_OP_VEXTRACT, "vextract", VIR_FORM_STD,
      VIR_TYPE_MASK_I | VIR_TYPE_MASK_F, VLANES, IMM, NONE, 0, VIR_EFFECT_P),
    R(VIR_OP_X86, "x86", VIR_FORM_STD,
      VIR_TYPE_MASK_VEC | VIR_TYPE_MASK_I | VIR_TYPE_MASK_WIDE, ANY, ANY, IMM,
      0, VIR_EFFECT_P),
    /* (not pure, so it stays; it writes nothing, so loads forward past it) */
    R(VIR_OP_PREFETCH, "prefetch", VIR_FORM_STD, VIR_TYPE_MASK_V, PTR, IMM,
      NONE, 0, VIR_EFFECT_U),
    R(VIR_OP_X86_DOT, "x86dot", VIR_FORM_STD, VIR_TYPE_MASK_WIDE, T, T, T, 0,
      VIR_EFFECT_P),
    R(VIR_OP_VREDUCE, "vreduce", VIR_FORM_STD, VIR_TYPE_MASK_I, VRED, NONE,
      NONE, 0, VIR_EFFECT_P),
    R(VIR_OP_BR, "br", VIR_FORM_BR, VIR_TYPE_MASK_V, BLK, NONE, EXT, 0,
      VIR_EFFECT_T),
    R(VIR_OP_BRIF, "brif", VIR_FORM_STD, VIR_TYPE_MASK_V, I, BLK, BLK,
      VIR_INSN_FLAG_LIKELY | VIR_INSN_FLAG_UNLIKELY, VIR_EFFECT_T),
    R(VIR_OP_SWITCH, "switch", VIR_FORM_SWITCH, VIR_TYPE_MASK_V, I, BLK, EXT, 0,
      VIR_EFFECT_T),
    R(VIR_OP_IBR, "ibr", VIR_FORM_IBR, VIR_TYPE_MASK_V, PTR, NONE, EXT, 0,
      VIR_EFFECT_T),
    R(VIR_OP_ASMGOTO, "asmgoto", VIR_FORM_ASMGOTO,
      VIR_TYPE_MASK_V | VIR_TYPE_MASK_ANY | VIR_TYPE_MASK_MULTI, TPL, EXT, EXT,
      0, VIR_EFFECT_T | VIR_EFFECT_C),
    R(VIR_OP_RET, "ret", VIR_FORM_RET, VIR_TYPE_MASK_V, NONE, NONE, EXT, 0,
      VIR_EFFECT_T),
    R(VIR_OP_TRAP, "trap", VIR_FORM_NONE, VIR_TYPE_MASK_V, NONE, NONE, NONE, 0,
      VIR_EFFECT_T),
    /* exceptions (8.8): invoke as call, its successors after its values in extra[c] */
    R(VIR_OP_INVOKE, "invoke", VIR_FORM_INVOKE,
      VIR_TYPE_MASK_V | VIR_TYPE_MASK_ANY | VIR_TYPE_MASK_MULTI, PTR, SIG, EXT,
      VIR_INSN_FLAG_CALL_NORETURN | VIR_INSN_FLAG_CALL_PURE |
          VIR_INSN_FLAG_CALL_CONST,
      VIR_EFFECT_T | VIR_EFFECT_C),
    R(VIR_OP_RESUME, "resume", VIR_FORM_STD, VIR_TYPE_MASK_V, PTR, NONE, NONE,
      0, VIR_EFFECT_T),
    R(VIR_OP_LANDINGPAD, "landingpad", VIR_FORM_LANDINGPAD, VIR_TYPE_MASK_MULTI,
      EXT, NONE, NONE, 0, VIR_EFFECT_C),
    R(VIR_OP_EHTYPEID, "ehtypeid", VIR_FORM_SYMBOL, VIR_TYPE_MASK_I32, SYMREF,
      NONE, NONE, 0, VIR_EFFECT_P),
};

const char *const vir_type_names[VIR_TYPE_COUNT] = {
    "void",  "i32",   "i64",   "f32",   "f64",   "ptr",   "multi",
    "f32x4", "i32x4", "f64x2", "i64x2", "i16x8", "i64x4", "i64x8"};
const char *const vir_integer_condition_names[10] = {
    "eq", "ne", "slt", "sle", "sgt", "sge", "ult", "ule", "ugt", "uge"};
const char *const vir_float_condition_names[8] = {"oeq", "une", "olt", "ole",
                                                  "ogt", "oge", "uno", "one"};

const vir_opcode_info *vir_opcode_find(const char *s, size_t n)
{
    for (int i = 0; i < 128; i++) {
        const char *nm = vir_opcode_table[i].name;

        if (nm && strlen(nm) == n && !memcmp(nm, s, n))
            return &vir_opcode_table[i];
    }
    return nullptr;
}

bool vir_opcode_is_constant(uint32_t op)
{
    return op >= VIR_OP_ICONST && op <= VIR_OP_LABELADDR;
}
bool vir_opcode_is_terminator(uint32_t op)
{
    return (op >= VIR_OP_BR && op <= VIR_OP_TRAP &&
            vir_opcode_table[op].name) ||
           op == VIR_OP_INVOKE || op == VIR_OP_RESUME;
}

uint32_t vir_type_size(uint32_t ty)
{
    return ty == VIR_TYPE_I32 || ty == VIR_TYPE_F32                         ? 4
           : ty == VIR_TYPE_I64 || ty == VIR_TYPE_F64 || ty == VIR_TYPE_PTR ? 8
           : ty == VIR_TYPE_I64X4                                           ? 32
           : ty == VIR_TYPE_I64X8                                           ? 64
           : vir_type_is_vector(ty)                                         ? 16
                                                                            : 0;
}

uint32_t vir_operand_type_fixed(uint32_t op, uint32_t ty, uint32_t k)
{
    switch (vir_opcode_table[op & 255].operand_kinds[k > 2 ? 2 : k]) {
    case VIR_OPERAND_KIND_T:
        return ty;
    case VIR_OPERAND_KIND_I32:
        return VIR_TYPE_I32;
    case VIR_OPERAND_KIND_F32:
        return VIR_TYPE_F32;
    case VIR_OPERAND_KIND_I64:
    case VIR_OPERAND_KIND_CONSTV:
        return VIR_TYPE_I64;
    case VIR_OPERAND_KIND_F64:
        return VIR_TYPE_F64;
    case VIR_OPERAND_KIND_PTR:
        return VIR_TYPE_PTR;
    case VIR_OPERAND_KIND_VI:
        return vir_type_vector_integer(ty);
    case VIR_OPERAND_KIND_VF:
        return vir_type_vector_float(ty);
    case VIR_OPERAND_KIND_ELEM:
        return vir_type_element(ty);
    case VIR_OPERAND_KIND_VLANES:
        return ty == VIR_TYPE_I32   ? VIR_TYPE_I32X4
               : ty == VIR_TYPE_I64 ? VIR_TYPE_I64X2
               : ty == VIR_TYPE_F32 ? VIR_TYPE_F32X4
               : ty == VIR_TYPE_F64 ? VIR_TYPE_F64X2
                                    : VIR_TYPE_VOID;
    case VIR_OPERAND_KIND_VRED:
        return ty == VIR_TYPE_I32   ? VIR_TYPE_I32X4
               : ty == VIR_TYPE_I64 ? VIR_TYPE_I64X2
                                    : VIR_TYPE_VOID;
    case VIR_OPERAND_KIND_BITC:
        return ty == VIR_TYPE_I32   ? VIR_TYPE_F32
               : ty == VIR_TYPE_F32 ? VIR_TYPE_I32
               : ty == VIR_TYPE_I64 ? VIR_TYPE_F64
               : ty == VIR_TYPE_F64 ? VIR_TYPE_I64
                                    : VIR_TYPE_VOID;
    default:
        return VIR_TYPE_VOID;
    }
}
