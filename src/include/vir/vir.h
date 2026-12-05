/*
 * VIR: the SSA intermediate representation used at -O2 (SPEC-vir.md).  This
 * is the public format: instruction, block, slot and function records
 * (section 3), types (4), opcodes (7.3, 8.1), flags (7.2), signature and group
 * encoding (9), the opcode table every tool reads, and the operations on a
 * function: construction, vir_cfg_build, vir_dominators_build, vir_uses_count and vir_canon.
 *
 * The module depends on nothing in frontend/c/, codegen/ or arch/.  Symbols, signatures
 * and asm templates of a text unit are in unit-local tables (vir_unit).
 *
 * Building a function (the builder form; the parser and the compiler's
 * builder use it):
 *
 *   vir_function_begin(&f, target, sym, fl);
 *   b = vir_block_add(&f, 0);			// opens block b: later appends go into it
 *   x = vir_insn_add(&f, VIR_OP_ADD, Type::I32, 0, p, q, 0);
 *   k = vir_constant_add(&f, VIR_OP_ICONST, Type::I32, 0, 5, 0);	// hash-consed (5.3)
 *   ...
 *   vir_canon(&f);				// 2.4: the form every pass receives
 *
 * In the builder form a constant may be created while a block is open: it
 * then lies inside that block's range (blk.insn_count counts it) and vir_canon moves
 * it to the constant region.  constant_count is 0 until then (verify rejects such a
 * function with S1).  The arrays of a function live in the thread's
 * vir_context (reserved once, reused by every function; nothing is allocated
 * or cleared per function); vir_function_begin invalidates the previous function.
 */
#ifndef VCC_VIR_H
#define VCC_VIR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <utility>

#include "common/buffer.h"
#include "common/span.h"

namespace vir
{
/* a landingpad clause word with this bit is a filter: the low bits its type count, the next words its
   types' symbols + 1 (SPEC-vir.md 8.8); the clause count counts words */
constexpr uint32_t LANDINGPAD_FILTER = 0x80000000u;

/* ---- 4: types ---- */
enum class Type : uint8_t {
    Void,
    I32,
    I64,
    F32,
    F64,
    Ptr,
    Multi,
    F32x4,
    I32x4,
    F64x2,
    I64x2, /* 128-bit vectors (RESEARCH-vectors.md 5.1; i8x16 is not in yet) */
    I16x8, /* load, store, vsplat (of an i32), add, sub, and, or, xor only */
    I64x4, /* 256 bits, x86-64 with AVX2: load, store, block parameters and the x86 operation */
    I64x8, /* 512 bits, x86-64 with AVX-512BW: as I64X4 */
};
inline constexpr uint32_t type_count = 14;
/* a pair of types as one switch label */
inline constexpr uint32_t type_pair(vir::Type a, vir::Type b)
{
    return std::to_underlying(a) * vir::type_count + std::to_underlying(b);
}
/* t's bit in a type set (the VIR_TYPE_MASK_* sets) */
inline constexpr uint32_t type_bit(vir::Type t)
{
    return 1u << std::to_underlying(t);
}
static inline bool type_is_vector(vir::Type ty)
{
    return ty >= vir::Type::F32x4 && ty <= vir::Type::I64x8; /* (enum order) */
}
/* a vector's lane type; a scalar's own */
static inline vir::Type type_element(vir::Type ty)
{
    if (ty == vir::Type::I16x8)
        return vir::Type::I32; /* (no 16-bit scalar) */
    if (ty == vir::Type::I64x4 || ty == vir::Type::I64x8)
        return vir::Type::I64;
    if (ty == vir::Type::F32x4) {
        return vir::Type::F32;
    } else if (ty == vir::Type::I32x4) {
        return vir::Type::I32;
    } else if (ty == vir::Type::F64x2) {
        return vir::Type::F64;
    } else if (ty == vir::Type::I64x2) {
        return vir::Type::I64;
    } else {
        return ty;
    }
}
/* the integer vector with a vector's lane width (its mask), the float one; Type::Void for a scalar */
static inline vir::Type type_vector_integer(vir::Type ty)
{
    if (ty == vir::Type::F32x4 || ty == vir::Type::I32x4) {
        return vir::Type::I32x4;
    } else if (ty == vir::Type::F64x2 || ty == vir::Type::I64x2) {
        return vir::Type::I64x2;
    } else {
        return vir::Type::Void;
    }
}
static inline vir::Type type_vector_float(vir::Type ty)
{
    if (ty == vir::Type::F32x4 || ty == vir::Type::I32x4) {
        return vir::Type::F32x4;
    } else if (ty == vir::Type::F64x2 || ty == vir::Type::I64x2) {
        return vir::Type::F64x2;
    } else {
        return vir::Type::Void;
    }
}

/* ---- 7.3, 8.1: opcodes ---- */
enum {
    VIR_OP_NOP = 0,
    VIR_OP_ICONST = 1,
    VIR_OP_FCONST = 2,
    VIR_OP_SYMADDR = 3,
    VIR_OP_SLOTADDR = 4,
    VIR_OP_LABELADDR = 5,
    VIR_OP_BPARAM = 6,
    VIR_OP_PARAM = 7,
    VIR_OP_PROJ = 8,
    VIR_OP_ADD = 10,
    VIR_OP_SUB = 11,
    VIR_OP_MUL = 12,
    VIR_OP_SDIV = 13,
    VIR_OP_UDIV = 14,
    VIR_OP_SREM = 15,
    VIR_OP_UREM = 16,
    VIR_OP_AND = 17,
    VIR_OP_OR = 18,
    VIR_OP_XOR = 19,
    VIR_OP_SHL = 20,
    VIR_OP_LSHR = 21,
    VIR_OP_ASHR = 22,
    VIR_OP_UMULHI = 23,
    VIR_OP_SMULHI = 24,
    VIR_OP_NEG = 25,
    VIR_OP_NOT = 26,
    VIR_OP_CLZ = 27,
    VIR_OP_CTZ = 28,
    VIR_OP_POPCNT = 29,
    VIR_OP_BSWAP = 30,
    VIR_OP_EXT = 31,
    VIR_OP_TRUNC = 32,
    VIR_OP_ICMP = 33,
    VIR_OP_FCMP = 34,
    VIR_OP_SELECT = 35,
    VIR_OP_FADD = 36,
    VIR_OP_FSUB = 37,
    VIR_OP_FMUL = 38,
    VIR_OP_FDIV = 39,
    VIR_OP_FNEG = 40,
    VIR_OP_FABS = 41,
    VIR_OP_FSQRT = 42,
    VIR_OP_FEXT = 43,
    VIR_OP_FTRUNC = 44,
    VIR_OP_S2F = 45,
    VIR_OP_U2F = 46,
    VIR_OP_F2S = 47,
    VIR_OP_F2U = 48,
    VIR_OP_BITCAST = 49,
    VIR_OP_PTRADD = 50,
    VIR_OP_PSUB = 51,
    VIR_OP_P2I = 52,
    VIR_OP_I2P = 53,
    VIR_OP_LOAD = 54,
    VIR_OP_STORE = 55,
    VIR_OP_MEMCPY = 56,
    VIR_OP_MEMSET = 57,
    VIR_OP_ALOAD = 58,
    VIR_OP_ASTORE = 59,
    VIR_OP_AXCHG = 60,
    VIR_OP_AXADD = 61,
    VIR_OP_ACAS = 62,
    VIR_OP_AFENCE = 63,
    VIR_OP_CALL = 64,
    VIR_OP_VA_START = 65,
    VIR_OP_VA_ARG = 66,
    VIR_OP_TLSADDR = 67,
    VIR_OP_ASM = 68,
    VIR_OP_BARRIER = 69,
    VIR_OP_FRAMEADDR = 70,
    VIR_OP_RETADDR = 71,
    VIR_OP_FMA = 9, /* (72-79 and 87-88 are vector operations) */
    /* vectors: add sub mul and or xor neg not, the f* operations, select, load and store take vector
	 * types as they are; a mask is an i32x4 whose lanes are 0 or -1 */
    VIR_OP_VSPLAT = 72,  /* a in every lane */
    VIR_OP_VSERIES = 73, /* lanes 0, 1, 2, ... */
    VIR_OP_VICMP = 74,
    VIR_OP_VFCMP =
        75, /* icmp's, fcmp's codes per lane: 0 or -1, in the integer vector of that lane width */
    VIR_OP_VBITSEL = 76, /* per bit: a ? b : c */
    VIR_OP_VS2F = 77,    /* signed lanes to float of the same width */
    VIR_OP_VREV = 78,    /* the lanes in reverse order */
    VIR_OP_VREDUCE = 79, /* the lanes' sum (i32x4 -> i32, i64x2 -> i64) */
    VIR_OP_VINSERT = 87,
    VIR_OP_VEXTRACT = 88, /* constant lane insert/extract */
    VIR_OP_BR = 80,
    VIR_OP_BRIF = 81,
    VIR_OP_SWITCH = 82,
    VIR_OP_IBR = 83,
    VIR_OP_ASMGOTO = 84,
    VIR_OP_RET = 85,
    VIR_OP_TRAP = 86,
    VIR_OP_CRC32C64 = 89, /* update a CRC32C with eight low-to-high bytes */
    /* exceptions (SPEC-vir.md 8.8) */
    VIR_OP_INVOKE =
        90, /* a call with two successors: normal, unwind (a terminator) */
    VIR_OP_RESUME =
        91, /* continue unwinding with the exception (a terminator) */
    VIR_OP_LANDINGPAD =
        92, /* a landing pad's first instruction: multi (exception ptr, selector i32) */
    VIR_OP_EHTYPEID = 93, /* the selector of a catch clause's type (i32) */
    VIR_OP_X86 = 94,      /* an x86 instruction on vectors: c says which */
    VIR_OP_PREFETCH = 96, /* x86-64: prefetch the line at a; b says which */
    VIR_OP_X86_DOT = 95,  /* vpdpbusd: a plus the byte products of b and c */
    VIR_OP_X86_GATHER =
        97, /* x86-64: the lanes at b + a[i] * scale, all lanes; c: as x86's (the scale in its immediate) */
    /* IEEE half precision (_Float16) in an i32's low 16 bits (SPEC-vir.md 7.6) */
    VIR_OP_HEXT = 98,   /* the half in a, exactly as an f32 or f64 */
    VIR_OP_HTRUNC = 99, /* the f32 or f64 a rounded to a half, in an i32 */
    VIR_OP_ALLOCA =
        100, /* a bytes on the stack (rounded up to 16), below everything allocated so far; their address */
    VIR_OP_STACKSAVE = 101, /* the stack pointer, for a later stackrestore */
    VIR_OP_STACKRESTORE =
        102, /* the stack pointer back to a stacksave's: frees what alloca took since */
    VIR_OP_SETJMP =
        103, /* __builtin_setjmp: the frame, the resume address and sp to the buffer at a; 0, or 1
                when __builtin_longjmp comes back (every register then lost) */
    VIR_OP_LONGJMP =
        104, /* __builtin_longjmp to the buffer at a (a terminator) */
    VIR_OP_HINT =
        107, /* arm64: the hint or barrier instruction word a (nop, yield, wfe, wfi, sev, sevl,
                clrex, isb, dmb, dsb); memory as a barrier */
    VIR_OP_FPCONTROL =
        106, /* the floating-point control register (arm64 FPCR), read (__builtin_flt_rounds) */
    VIR_OP_DEBUGTRAP =
        105, /* a breakpoint execution may resume after (a: its immediate; arm64 brk #a, x86 int3) */
    VIR_OP_X87 =
        108, /* x86-64's x87 long double, in 16-byte objects at addresses (SPEC-vir.md 7.6.3); c: VIR_X87_* */
    VIR_OP_TARGET_FIRST =
        128, /* 128-255: target instructions introduced by lowering */
    VIR_OP_COUNT = 256
};

/* ---- 7.6.3: what an x87 instruction does (its c; a is an object's address) ---- */
enum class X87Op : uint8_t {
    Add = 0, /* *a = *a + *b (b an address) */
    Subtract = 1,
    Multiply = 2,
    Divide = 3,
    Negate = 4,     /* *a = -*b */
    SquareRoot = 5, /* *a = sqrt(*b) */
    FromFloat = 6,  /* *a = the f32 or f64 b */
    FromInt = 7,    /* *a = the i64 b, signed */
    ToFloat =
        8, /* the f32 or f64 result: *a rounded (b: 16 bytes of scratch) */
    ToInt =
        9, /* the result: *a truncated to a signed integer of 2, 4 or 8 bytes (bits 8-11; an i32 or i64, zero-extended), b 16 bytes of scratch */
    Compare = 10, /* the i32 result: *a ? *b as fcmp's condition in bits 8-11 */
    Test = 11,    /* the i32 result: *a != 0 (a NaN is true) */
};
/* bit 1 of a group's flags: a result in st(0) (and st(1)), each v128 piece
   one x87 value's 16 bytes (x86-64, 7.6.3) */
inline constexpr uint32_t GROUP_X87 = 2;
/* an x87 instruction's operation and its condition or width (bits 8-11) */
inline constexpr vir::X87Op x87_code(uint32_t c)
{
    return static_cast<vir::X87Op>(c & 0xff);
}
/* the c of an x87 instruction: op, and its condition or width in bits 8-11 */
inline constexpr uint32_t x87_operand(vir::X87Op op, uint32_t condition = 0)
{
    return std::to_underlying(op) | condition << 8;
}
inline constexpr uint32_t x87_condition(uint32_t c)
{
    return (c >> 8) & 15;
}

/* ---- 7.2: instruction flags ---- */
enum {
    VIR_INSN_FLAG_NSW = 1,
    VIR_INSN_FLAG_NUW = 2,   /* add sub mul shl neg */
    VIR_INSN_FLAG_EXACT = 4, /* sdiv udiv lshr ashr */
    VIR_INSN_FLAG_NZ = 8,    /* clz ctz */
    VIR_INSN_FLAG_INB = 16,  /* ptradd: reserved, 0 */
    VIR_INSN_FLAG_MS = 4,    /* load, ext: sign-extend */
    /* x86dot: a plus b times c lane by lane in float, fused (vfmadd231ps),
       not vpdpbusd */
    VIR_INSN_FLAG_DOT_FMA = 1,
    VIR_INSN_FLAG_DOT_BLEND =
        2, /* x86dot: vblendvps: b where the sign bit of c is set, else a */
    /* x86dot: vblendmps (_PS) or vpblendmd (_D) by the low 16 bits of the i32 c:
       b where a bit is set, else a */
    VIR_INSN_FLAG_DOT_MASK_BLEND_PS = 4,
    VIR_INSN_FLAG_DOT_MASK_BLEND_D = 8,
    VIR_INSN_FLAG_DOT_PERMI2PD = 16,
    VIR_INSN_FLAG_VOL = 0x100, /* load store atomics: volatile */
    VIR_INSN_FLAG_CALL_NORETURN = 1,
    VIR_INSN_FLAG_CALL_PURE = 2,
    VIR_INSN_FLAG_CALL_CONST = 4,
    VIR_INSN_FLAG_CALL_MUSTTAIL = 8, /* lowered as a jump out of the function */
    VIR_INSN_FLAG_LIKELY = 1,
    VIR_INSN_FLAG_UNLIKELY = 2, /* brif */
    VIR_INSN_FLAG_NEGP = 1,
    VIR_INSN_FLAG_NEGC = 2 /* fma: the product, the addend negated */
};
/* load store atomics: bits 0-1 log2 width, 4-7 log2 alignment */
#define VIR_INSN_FLAG_WIDTH_LOG2(fl) ((fl) & 3)
/* VIR_OP_BARRIER's flags: what it holds besides ordering memory accesses */
enum class BarrierKind : uint16_t {
    Compiler = 0, /* nothing (an empty asm) */
    Int3 = 1,     /* x86-64 int3 */
    Ud2 = 2,      /* x86-64 ud2, not a terminator */
    Pause = 3,    /* x86-64 pause */
    Nop = 4,      /* nop */
};
/* a VIR_OP_BARRIER's kind, from its flags */
inline constexpr vir::BarrierKind barrier_kind(uint32_t flags)
{
    return static_cast<vir::BarrierKind>(flags);
}
/* their names in VIR text, by kind ("" for BarrierKind::Compiler) */
inline constexpr const char *barrier_kind_names[] = {"", "int3", "ud2", "pause",
                                                     "nop"};
#define VIR_INSN_FLAG_ALIGN_LOG2(fl) (((fl) >> 4) & 15)
#define VIR_INSN_FLAG_SOURCE_ALIGN_LOG2(fl)                                    \
    (((fl) >> 8) & 15) /* memcpy: the source's */

/* ---- 3.2, 3.3, 3.4: flags of blocks, slots, functions ---- */
enum {
    VIR_BLOCK_FLAG_LOOP = 1,
    VIR_BLOCK_FLAG_ADDR = 2,
    VIR_BLOCK_FLAG_COLD = 4,
    VIR_BLOCK_FLAG_LPAD =
        8 /* a landing pad: reached by unwind edges only (8.8) */
};
enum { VIR_SLOT_FLAG_PARAM = 1, VIR_SLOT_FLAG_EXPOSED = 2 };
enum {
    VIR_FUNCTION_FLAG_NOFP = 1,
    VIR_FUNCTION_FLAG_FENV = 2,
    VIR_FUNCTION_FLAG_NULLINVALID = 4,
    VIR_FUNCTION_FLAG_VARIADIC = 8,
    VIR_FUNCTION_FLAG_NORETURN = 16,
    VIR_FUNCTION_FLAG_LOCAL =
        32, /* the symbol is local to the unit (text form: `local`) */
    VIR_FUNCTION_FLAG_EXPOSURE =
        64, /* VIR_SLOT_FLAG_EXPOSED of every slot is valid (computed by `mem`, checked by M1) */
    VIR_FUNCTION_FLAG_EH =
        128 /* has a personality routine (personality): may invoke, have landing pads, resume (8.8) */
};
enum class Target : uint32_t { None, X86_64Linux, A64Linux, A64Darwin };
inline constexpr uint32_t target_count = 4;

#define VIR_BLOCK_NONE 0xffffffffu

/* The analyses a function has computed and that nothing has invalidated since.  vir_cfg_build and
 * vir_dominators_build are the getters: they return at once when their bit is set and compute otherwise.
 * Whatever changes blocks or edges calls vir_analyses_invalidate (construction does). */
enum { VIR_VALID_CFG = 1, VIR_VALID_DOM = 2 };

/* ---- 3: the records ---- */
struct Insn {
    uint8_t op;     /* VO_* */
    vir::Type type; /* of the result */
    uint16_t flags; /* per-op flags (7.2) */
    uint32_t a, b,
        c; /* per op: a value, an immediate, a table index or an extra offset */
};
_Static_assert(sizeof(vir::Insn) == 16,
               "vir_ins is 16 bytes (SPEC-vir.md 3.1)");

struct Block {
    uint32_t first, insn_count; /* instructions [first, first+n) */
    uint16_t
        parameter_count; /* the first nparam instructions are VIR_OP_BPARAM */
    uint16_t
        flags; /* VIR_BLOCK_FLAG_LOOP header, VIR_BLOCK_FLAG_ADDR address taken, VIR_BLOCK_FLAG_COLD */
    uint16_t depth; /* loop nesting, 0 outside loops */
    uint16_t pad;
    uint32_t predecessor_first,
        predecessor_count; /* predecessors: extra[pred .. pred+npred), block ids; valid after vir_cfg_build */
    uint32_t
        immediate_dominator; /* immediate dominator (block 0: itself); VIR_BLOCK_NONE if unreachable; valid after vir_dominators_build */
    uint32_t preorder,
        preorder_last; /* dominator-tree preorder number and the largest one in the subtree (22.5) */
};
_Static_assert(sizeof(vir::Block) == 36, "vir_blk is 36 bytes");

struct Slot {
    uint64_t size;
    uint32_t align; /* power of two */
    uint32_t
        flags; /* VIR_SLOT_FLAG_PARAM incoming memory argument, VIR_SLOT_FLAG_EXPOSED (computed, 6.4) */
    int64_t hint; /* frame offset the builder proposes; INT64_MIN: none */
};
_Static_assert(sizeof(vir::Slot) == 24, "vir_slot is 24 bytes");

/* 22.7: a run of instructions with one source location (loc: the compiler's id) */
struct Location {
    uint32_t first; /* first instruction index of the run */
    uint32_t source_location;
};

struct Function {
    uint32_t version; /* 1 */
    vir::Target target;
    uint32_t symbol;    /* the function's symbol (emitter ref) */
    uint32_t signature; /* extra offset of its signature (section 9) */
    uint32_t flags;     /* VF_* */
    uint32_t
        personality; /* with VIR_FUNCTION_FLAG_EH: the personality routine's symbol */
    vir::Insn *insns;
    uint32_t insn_count,
        constant_count; /* nconst: end of the constant region */
    vir::Block *blocks;
    uint32_t block_count;
    vir::Slot *slot;
    uint32_t slot_count;
    uint32_t *extra;
    uint32_t extra_count;
    vir::Location *locations;
    uint32_t location_count;
    uint32_t *
        scratch; /* per value: scratch for the running pass, undefined between passes */
    uint32_t
        valid; /* VIR_VALID_*: the analyses whose results in blk[] are current (vir_analyses_invalidate) */

    /* the block_count elements at blocks */
    auto blocks_range() const
    {
        return common::vspan(blocks, block_count);
    }
};

/* ---- a switch's cases (SPEC 6: extra[c] = n, then per case lo, hi, block; an i64 selector's
   bounds are two words each, low first) ---- */
static inline uint32_t switch_stride(vir::Type selector_type)
{
    if (selector_type == vir::Type::I64) {
        return 5;
    } else {
        return 3;
    }
}

struct SwitchCase {
    uint64_t lo, hi; /* inclusive */
    uint32_t block;
};

static inline uint32_t switch_count(const vir::Function *f, const vir::Insn *in)
{
    return f->extra[in->c];
}

static inline vir::SwitchCase switch_case_get(const vir::Function *f,
                                              const vir::Insn *in, uint32_t k)
{
    vir::SwitchCase r;
    bool wide = f->insns[in->a].type == vir::Type::I64;
    const uint32_t *w =
        &f->extra[in->c + 1 + static_cast<size_t>(k) * (wide ? 5 : 3)];

    if (wide) {
        r.lo = static_cast<uint64_t>(w[1]) << 32 | w[0];
    } else {
        r.lo = w[0];
    }
    if (wide) {
        r.hi = static_cast<uint64_t>(w[3]) << 32 | w[2];
    } else {
        r.hi = w[1];
    }
    int selected;
    if (wide) {
        selected = 4;
    } else {
        selected = 2;
    }
    r.block = w[selected];
    return r;
}

/* The lowerings' rule for a jump table: six cases or more, a span under 4096 that the cases
   fill to at least a quarter (a range counts at most 64).  *low and *span: the table's first
   value and its last minus its first. */
static inline bool switch_is_dense(const vir::Function *f, const vir::Insn *in,
                                   uint64_t *low, uint64_t *span)
{
    uint32_t n = vir::switch_count(f, in);
    uint64_t lo = 0, sp = 0, count = 0;

    if (n) {
        lo = vir::switch_case_get(f, in, 0).lo;
        sp = vir::switch_case_get(f, in, n - 1).hi - lo;
        for (uint32_t k = 0; k < n; k++) {
            vir::SwitchCase c = vir::switch_case_get(f, in, k);

            /* (hi - lo + 1 wraps to 0 for a range of all 2^64 values) */
            if (c.hi - c.lo >= 64) {
                count += 64;
            } else {
                count += c.hi - c.lo + 1;
            }
        }
    }
    if (low)
        *low = lo;
    if (span)
        *span = sp;
    return n >= 6 && sp < 4096 && sp + 1 <= 4 * count;
}

/* ---- 9: signatures ---- */
enum { VIR_GROUP_NONE, VIR_GROUP_REG, VIR_GROUP_MEM, VIR_GROUP_SRET };
enum {
    VIR_CLASS_NONE,
    VIR_CLASS_INT,
    VIR_CLASS_F32,
    VIR_CLASS_F64,
    /* a vector of 16, 32 or 64 bytes in one vector register (SysV's
       __m128, __m256, __m512) */
    VIR_CLASS_V128,
    VIR_CLASS_V256,
    VIR_CLASS_V512
}; /* piece classes; 0 is an unused slot */
#define VIR_GROUP_KIND(w0) ((w0) & 15)
#define VIR_GROUP_PIECE_COUNT(w0) (((w0) >> 4) & 15)
/* (pieces 4 to 7 have piece 3's class) */
#define VIR_GROUP_CLASS(w0, i)                                                 \
    (((w0) >> (8 + 4 * ((i) - ((i) > 3) * ((i) - 3)))) & 15)
#define VIR_GROUP_FLAGS(w0) ((w0) >> 24)
#define VIR_GROUP_SIZE(w1) ((w1) & 0x0fffffffu)
#define VIR_GROUP_ALIGN_LOG2(w1) ((w1) >> 28)
#define VIR_GROUP_UNNAMED                                                      \
    1u /* bit 0 of the flags: an unnamed (variadic) argument */
#define VIR_GROUP_RESULT                                                       \
    0xffffu /* `param` group index of the result group (SRET pointer) */
#define VIR_SIGNATURE_HEADER(ngroups, variadic)                                \
    ((uint32_t)(ngroups) | ((uint32_t)(variadic) << 16))
#define VIR_SIGNATURE_GROUP_COUNT(w) ((w) & 0xffffu)
#define VIR_SIGNATURE_IS_VARIADIC(w) (((w) >> 16) & 1)
/* bit 17: x86-64, Microsoft's convention (ms_abi, or Windows x64's own) */
inline constexpr uint32_t VIR_SIGNATURE_MS = 1u << 17;
inline constexpr bool signature_is_ms(uint32_t w)
{
    return ((w >> 17) & 1) != 0;
}
/* word 0 of a group: kind, n pieces (1 to 8), classes c[0..3] (c[3] also
   that of pieces 4 to 7), flags */
#define VIR_GROUP_WORD0(kind, n, c0, c1, c2, c3, fl)                           \
    ((uint32_t)(kind) | ((uint32_t)(n) << 4) | ((uint32_t)(c0) << 8) |         \
     ((uint32_t)(c1) << 12) | ((uint32_t)(c2) << 16) |                         \
     ((uint32_t)(c3) << 20) | ((uint32_t)(fl) << 24))
#define VIR_GROUP_WORD1(size, lalign)                                          \
    ((uint32_t)(size) | ((uint32_t)(lalign) << 28))

/* ---- 18: limits ---- */
#define VIR_MAX_INS ((uint32_t)1 << 28)
#define VIR_MAX_BLK ((uint32_t)1 << 24)
#define VIR_MAX_SLOT ((uint32_t)1 << 24)
#define VIR_MAX_EXTRA ((uint32_t)1 << 28)
#define VIR_MAX_LOC ((uint32_t)1 << 26)
#define VIR_MAX_CONST                                                          \
    ((uint32_t)1 << 23) /* the constant table has 2^24 entries */
#define VIR_MAX_SWITCH ((uint32_t)1 << 20)
#define VIR_MAX_BPARAM                                                         \
    65535u /* a block's parameters (vir_block.parameter_count is 16 bits) */

/* ---- the opcode table: what the printer, the parser and the verifier read ---- */
enum { /* result type sets */
       VIR_TYPE_MASK_V = vir::type_bit(vir::Type::Void),
       VIR_TYPE_MASK_I32 = vir::type_bit(vir::Type::I32),
       VIR_TYPE_MASK_I64 = vir::type_bit(vir::Type::I64),
       VIR_TYPE_MASK_F32 = vir::type_bit(vir::Type::F32),
       VIR_TYPE_MASK_F64 = vir::type_bit(vir::Type::F64),
       VIR_TYPE_MASK_PTR = vir::type_bit(vir::Type::Ptr),
       VIR_TYPE_MASK_MULTI = vir::type_bit(vir::Type::Multi),
       VIR_TYPE_MASK_I = vir::VIR_TYPE_MASK_I32 | vir::VIR_TYPE_MASK_I64,
       VIR_TYPE_MASK_F = vir::VIR_TYPE_MASK_F32 | vir::VIR_TYPE_MASK_F64,
       VIR_TYPE_MASK_ANY = vir::VIR_TYPE_MASK_I | vir::VIR_TYPE_MASK_F |
           vir::VIR_TYPE_MASK_PTR,
       VIR_TYPE_MASK_F32X4 = vir::type_bit(vir::Type::F32x4),
       VIR_TYPE_MASK_I32X4 = vir::type_bit(vir::Type::I32x4),
       VIR_TYPE_MASK_F64X2 = vir::type_bit(vir::Type::F64x2),
       VIR_TYPE_MASK_I64X2 = vir::type_bit(vir::Type::I64x2),
       VIR_TYPE_MASK_I16X8 = vir::type_bit(vir::Type::I16x8),
       VIR_TYPE_MASK_I64X4 = vir::type_bit(vir::Type::I64x4),
       VIR_TYPE_MASK_I64X8 = vir::type_bit(vir::Type::I64x8),
       VIR_TYPE_MASK_WIDE = vir::VIR_TYPE_MASK_I64X4 | vir::VIR_TYPE_MASK_I64X8,
       VIR_TYPE_MASK_VI = vir::VIR_TYPE_MASK_I32X4 | vir::VIR_TYPE_MASK_I64X2,
       VIR_TYPE_MASK_VF = vir::VIR_TYPE_MASK_F32X4 | vir::VIR_TYPE_MASK_F64X2,
       VIR_TYPE_MASK_VEC = vir::VIR_TYPE_MASK_VI | vir::VIR_TYPE_MASK_VF
};
enum {                        /* operand kinds (a, b, c) */
       VIR_OPERAND_KIND_NONE, /* must be 0 */
       VIR_OPERAND_KIND_T,    /* a value of the result's type */
       VIR_OPERAND_KIND_I,    /* a value, i32 or i64 */
       VIR_OPERAND_KIND_I32,
       VIR_OPERAND_KIND_I64,
       VIR_OPERAND_KIND_PTR,
       VIR_OPERAND_KIND_F32,
       VIR_OPERAND_KIND_F64,
       VIR_OPERAND_KIND_F,   /* a value, f32 or f64 */
       VIR_OPERAND_KIND_ANY, /* a value of any type but void and multi */
       VIR_OPERAND_KIND_X,   /* icmp: i32, i64 or ptr, both the same */
       VIR_OPERAND_KIND_FP,  /* fcmp: f32 or f64, both the same */
       VIR_OPERAND_KIND_VI, /* the integer vector with the result's lane width (a mask; vs2f's operand) */
       VIR_OPERAND_KIND_VF, /* the float vector with the result's lane width (vfcmp) */
       VIR_OPERAND_KIND_ELEM, /* a value of the result's lane type (vsplat) */
       VIR_OPERAND_KIND_VRED, /* the integer vector whose lanes have the result's type (vreduce) */
       VIR_OPERAND_KIND_VLANES, /* vector whose element type is the scalar result */
       VIR_OPERAND_KIND_MULTI, /* a value of type multi (proj) */
       VIR_OPERAND_KIND_BITC, /* bitcast: i32 for f32, f32 for i32, i64 for f64, f64 for i64 */
       VIR_OPERAND_KIND_IMM, /* an immediate */
       VIR_OPERAND_KIND_BLK, /* a block id */
       VIR_OPERAND_KIND_EXT, /* an extra offset */
       VIR_OPERAND_KIND_SIG, /* an extra offset of a signature (call) */
       VIR_OPERAND_KIND_GRP, /* an extra offset of one argument group (va_arg) */
       VIR_OPERAND_KIND_TPL,    /* an asm template id */
       VIR_OPERAND_KIND_SYMREF, /* a unit symbol (tlsaddr) */
       VIR_OPERAND_KIND_CONSTV /* a value that must be an iconst (memcpy, memset size) */
};
enum { /* effects, 7.3 */
       VIR_EFFECT_P = 1,
       VIR_EFFECT_R = 2,
       VIR_EFFECT_W = 4,
       VIR_EFFECT_U = 8,
       VIR_EFFECT_C = 16,
       VIR_EFFECT_T = 32,
       VIR_EFFECT_A = 64,
       VIR_EFFECT_F = 128,
       VIR_EFFECT_UF = 256 /* U only when a UB flag is set (U*) */
};
enum { /* text forms, 11.4 */
       VIR_FORM_STD,
       VIR_FORM_NONE,
       VIR_FORM_CC,
       VIR_FORM_EXT,
       VIR_FORM_LOAD,
       VIR_FORM_STORE,
       VIR_FORM_ATOM,
       VIR_FORM_MEMCPY,
       VIR_FORM_PARAM,
       VIR_FORM_CALL,
       VIR_FORM_VAARG,
       VIR_FORM_ASM,
       VIR_FORM_ASMGOTO,
       VIR_FORM_BR,
       VIR_FORM_SWITCH,
       VIR_FORM_IBR,
       VIR_FORM_RET,
       VIR_FORM_CONST,
       VIR_FORM_BPARAM,
       VIR_FORM_TLS,
       VIR_FORM_INVOKE,     /* call's, then `-> bN unwind bM` */
       VIR_FORM_LANDINGPAD, /* `landingpad [cleanup] [catch @T | catch 0]...` */
       VIR_FORM_SYMBOL      /* `ehtypeid @T` */
};
struct OpcodeInfo {
    const char *name; /* NULL: not an opcode */
    uint8_t op, form;
    uint16_t type_mask;       /* allowed result types (TM_*) */
    uint8_t operand_kinds[3]; /* operand kinds of a, b, c */
    uint16_t flags_mask;      /* allowed flag bits (7.2); more bits must be 0 */
    uint16_t effects;         /* EF_* */
};
extern const vir::OpcodeInfo opcode_table[256];
const vir::OpcodeInfo *opcode_find(const char *s,
                                   size_t n); /* by name, or NULL */

extern const char *const type_names[vir::type_count];
/* t's name in the text form */
inline const char *type_name(vir::Type t)
{
    return type_names[std::to_underlying(t)];
}
/* t is one of the enumerators (a parsed or corrupt instruction may hold any byte) */
inline bool type_is_valid(vir::Type t)
{
    return std::to_underlying(t) < vir::type_count;
}
/* ... its name, "?" for a byte that is none */
inline const char *type_name_or_unknown(vir::Type t)
{
    if (vir::type_is_valid(t))
        return vir::type_name(t);
    return "?";
}
extern const char *const integer_condition_names[10],
    *const float_condition_names[8];
bool opcode_is_constant(uint32_t op);
bool opcode_is_terminator(uint32_t op);
/* call and invoke (8.8): an invoke is a call that ends its block */
static inline bool op_is_call(uint32_t op)
{
    return op == vir::VIR_OP_CALL || op == vir::VIR_OP_INVOKE;
}
/* the type the operand position fixes, or Type::Void when the text needs a `:type` suffix (11.5) */
vir::Type operand_type_fixed(uint32_t op, vir::Type ty, uint32_t k);
uint32_t type_size(vir::Type ty); /* bytes of a scalar type, 0 otherwise */

/* ---- the thread's memory (22.2, 22.3) ---- */
struct Context;
vir::Context *context_get(void);
bool is_failed(
    void); /* a limit (section 18) was exceeded; cleared by vir_function_begin */

/* ---- construction ---- */
void function_begin(vir::Function *f, vir::Target target, uint32_t sym,
                    uint32_t fl);
uint32_t constant_add(vir::Function *f, uint32_t op, vir::Type ty, uint32_t a,
                      uint32_t b, uint32_t c); /* hash-consed; 0 on failure */
uint32_t constant_raw_add(vir::Function *f, uint32_t op, vir::Type ty,
                          uint32_t a, uint32_t b,
                          uint32_t c); /* not unified (tests) */
uint32_t block_add(vir::Function *f, uint16_t fl);
uint32_t insn_add(vir::Function *f, uint32_t op, vir::Type ty, uint32_t fl,
                  uint32_t a, uint32_t b, uint32_t c);
uint32_t slot_add(vir::Function *f, uint64_t size, uint32_t align, uint32_t fl,
                  int64_t hint);
uint32_t extra_add(vir::Function *f, const uint32_t *w,
                   uint32_t n); /* offset of a copy of w[0..n); 0 on failure */
void location_add(vir::Function *f,
                  uint32_t loc); /* a run starting at the next instruction */

/* ---- analyses and the canonical form ---- */
bool cfg_build(
    vir::Function *
        f); /* blocks[].predecessor_first/predecessor_count (computed once until invalidated); false if a terminator's target is out of range */
bool dominators_build(
    vir::Function *
        f); /* blocks[].immediate_dominator/preorder/preorder_last (Cooper-Harvey-Kennedy), computed once until invalidated; needs vir_cfg_build */
/* stack colouring: slots whose lifetimes never overlap share storage.  group[s] is slot s's
 * group (one frame object each, group_size/group_align of it, arrays of slot_count); returns the
 * number of groups.  Exposed and param slots, and those apart[s] marks (may be null), keep their own;
 * alone[s] (may be null) is 1 for each slot kept to itself, so also every slot of a function too
 * large to analyse. */
uint32_t slot_colour(vir::Function *f, const uint8_t *apart, uint32_t *group,
                     uint64_t *group_size, uint32_t *group_align,
                     uint8_t *alone);
static inline void analyses_invalidate(
    vir::Function
        *f) /* blocks, edges or terminators changed: every analysis is stale */
{
    f->valid = 0;
}
static inline bool block_dominates(const vir::Function *f, uint32_t a,
                                   uint32_t b) /* a dominates b (reflexive) */
{
    return f->blocks[a].preorder <= f->blocks[b].preorder &&
           f->blocks[b].preorder <= f->blocks[a].preorder_last;
}
/* low32 has nins bytes: nonzero if every use needs only the low 32 bits.
 * ret32: the target ABI ignores the integer return value's high half. */
void demand_low32_compute(vir::Function *f, bool ret32, uint8_t *low32);
uint32_t value_possible_bits(
    const vir::Function *f, uint32_t v,
    unsigned depth); /* possible one bits; UINT32_MAX when unknown */
/* Read exactly 2/4/8 big-endian bytes; private consecutive expression in [first, limit). */
unsigned big_endian_read_match(const vir::Function *f, const uint8_t *uses,
                               uint32_t first, uint32_t limit, uint32_t *last);
/* v is shl.nsw.i32 followed by its signed widening; widening may precede scaling. */
bool sign_extend_shift_match(const vir::Function *f, uint32_t v,
                             unsigned *count);
void uses_count(
    const vir::Function *f,
    uint8_t
        *cnt); /* use count per value, saturating at 255; cnt has nins bytes */
bool canon(
    vir::Function *
        f); /* 2.4; false (function unchanged) when it exceeds a limit or its graph is malformed */

/* iterating the value operands and the block references of an instruction */
struct OperandIterator {
    vir::Function *function;
    vir::Insn *insn;
    uint32_t field_mask,
        field_index; /* fields a, b, c still to yield (bit mask), the next one */
    uint32_t base, count, stride,
        index;    /* the extra words: base + i * stride, for i < n */
    uint32_t pos; /* 0 a, 1 b, 2 c, 3 an extra word: the word last returned */
};
/* The state is read when the iterator is made, so the instruction's fields
 * may be rewritten while it runs.  Values mode: every operand that is a
 * value (including the lists of call, br, ret, asm); blocks mode: every
 * block id (successors of a terminator, in operand order; labeladdr's) */
void operand_iterator_init(vir::OperandIterator *it, vir::Function *f,
                           vir::Insn *in, bool blocks);
uint32_t *operand_iterator_next(
    vir::OperandIterator *
        it); /* the next word (a value index or a block id) to read or rewrite; NULL at the end */

/* ---- units: the text form's world (2.5) ---- */
enum class SymbolKind : uint8_t {
    Extern,
    Data,
    ThreadData,
    Function,
    Undeclared
};
struct Item { /* a data item: `i32 5`, `zero 8`, `bytes "..."`, `ptr @x+4` */
    uint8_t type;    /* VT_*, or 0xff zero, 0xfe bytes */
    uint32_t symbol; /* ptr item: the symbol + 1, or 0 */
    uint64_t value;  /* the value, the addend, the zero count, the byte count */
    const char *bytes;
};
/* an item's type (not the zero or bytes sentinels) */
inline vir::Type item_type(const vir::Item *it)
{
    return static_cast<vir::Type>(it->type);
}
struct UnitSymbol {
    const char *name;
    vir::SymbolKind kind;
    uint32_t align, item_count,
        item_first;        /* data: align, items [item0, item0+nitem) */
    uint32_t line, column; /* first mention (for errors) */
};
struct UnitSignature {
    uint32_t offset, count;
}; /* words [off, off+n) of unit->sigw */
struct UnitAsm {
    const char *asm_template;
    uint32_t output_count, input_count, clobber_count, labels;
    const char **outputs, **inputs, **clobbers;
};
struct Unit {
    uint32_t version;
    vir::Target target;
    vir::UnitSymbol *symbols;
    uint32_t symbol_count, symbol_capacity;
    vir::UnitSignature *signatures;
    uint32_t signature_count, signature_capacity;
    uint32_t *signature_words;
    uint32_t signature_word_count, signature_word_capacity;
    vir::UnitAsm *asms;
    uint32_t asm_count, asm_capacity;
    vir::Item *item;
    uint32_t item_count, item_capacity;
    vir::Function *functions;
    uint32_t function_count,
        function_capacity; /* saved copies; vir_function_load puts one into the thread's context */
    uint32_t *function_symbols; /* per function: its unit symbol */
    void **heap;
    uint32_t heap_size,
        heap_capacity; /* what the unit owns, freed by vir_unit_free */

    /* the symbol_count elements at symbols */
    auto symbols_range() const
    {
        return common::vspan(symbols, symbol_count);
    }
};
void unit_init(vir::Unit *u);
void unit_free(vir::Unit *u);
void function_save(vir::Unit *u, const vir::Function *f,
                   uint32_t sym); /* appends a malloc'ed copy */
void function_load(
    vir::Function *f, const vir::Unit *u,
    uint32_t
        i); /* into the thread's context (invalidates the current function) */
void function_store(vir::Unit *u, uint32_t i,
                    const vir::Function *f); /* replace copy i */
uint32_t
unit_symbol_intern(vir::Unit *u, const char *name,
                   size_t n); /* find or add (kind SymbolKind::Undeclared) */
uint32_t unit_signature_words_intern(vir::Unit *u, const uint32_t *w,
                                     uint32_t n); /* find or add; the index */

/* ---- text form (11) ---- */
struct ParseError {
    uint32_t line, col;
    char message[200];
};
bool parse(vir::Unit *u, const char *src, size_t n,
           vir::ParseError *err); /* false: err says where */
void print_function(common::Buffer *b, const vir::Unit *u,
                    const vir::Function *f);
void print_unit(
    common::Buffer *b,
    const vir::Unit
        *u); /* the functions through vir_function_load, one at a time */
const char *target_name(vir::Target t);
void print_signature(
    common::Buffer *b,
    const uint32_t *w); /* `(int, f64, ...) -> int` for the signature words w */
void print_group(common::Buffer *b, uint32_t w0, uint32_t w1);

/* ---- verifier (12) ---- */
/* checks every rule of section 12; each failure is appended to out as
 * `@func bN.I: RULE: message` (the first max); returns the number of failures */
uint32_t verify(vir::Function *f, const vir::Unit *u, common::Buffer *out,
                uint32_t max);
const char *
function_name(const vir::Unit *u,
              const vir::Function *f); /* the name of f's symbol, or "?" */

/* The compare `a CODE b` (icmp's code, operands a and b) asks for the carry of p = add x, y or
 * the borrow of p = sub x, y: true exactly when it carried or borrowed (Carry::Set), or exactly
 * when it did not (Carry::Clear).  The carry of an addition is `p <u x`, `p <u y` and their
 * mirrors; the borrow of a subtraction is `x <u y`.  Used by the builder's carry placement and by
 * the lowerings that read such a compare from the flags of p. */
enum class Carry : uint8_t { None, Set, Clear };

static inline vir::Carry carry_compare_kind(uint32_t op, uint32_t p, uint32_t x,
                                            uint32_t y, int code, uint32_t a,
                                            uint32_t b)
{
    bool straight, mirrored;

    if (op == vir::VIR_OP_ADD) {
        straight = a == p && (b == x || b == y); /* p ? operand */
        mirrored = b == p && (a == x || a == y); /* operand ? p */
    } else if (op == vir::VIR_OP_SUB) {
        straight = a == x && b == y;
        mirrored = a == y && b == x;
    } else {
        return vir::Carry::None;
    }
    switch (code) {
    case 6: /* a <u b */
        if (straight)
            return vir::Carry::Set;
        break;
    case 9: /* a >=u b */
        if (straight)
            return vir::Carry::Clear;
        break;
    case 8: /* a >u b */
        if (mirrored)
            return vir::Carry::Set;
        break;
    case 7: /* a <=u b */
        if (mirrored)
            return vir::Carry::Clear;
        break;
    default:
        break;
    }
    return vir::Carry::None;
}

} // namespace vir
#endif
