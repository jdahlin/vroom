/*
 * VIR: the SSA intermediate representation used at -O2 (SPEC-vir.md).  This
 * is the public format: instruction, block, slot and function records
 * (section 3), types (4), opcodes (7.3, 8.1), flags (7.2), signature and group
 * encoding (9), the opcode table every tool reads, and the operations on a
 * function: construction, vir_cfg_build, vir_dominators_build, vir_uses_count and vir_canon.
 *
 * The module depends on nothing in frontend/cplusplus/c/, codegen/ or arch/.  Symbols, signatures
 * and asm templates of a text unit are in unit-local tables (vir_unit).
 *
 * Building a function (the builder form; the parser and the compiler's
 * builder use it):
 *
 *   vir_function_begin(&f, target, sym, fl);
 *   b = vir_block_add(&f, 0);			// opens block b: later appends go into it
 *   x = vir_insn_add(&f, Op::Add, Type::I32, 0, p, q, 0);
 *   k = vir_constant_add(&f, Op::Iconst, Type::I32, 0, 5, 0);	// hash-consed (5.3)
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
#include <array>
#include <utility>

#include "port/fd.h"
#include "common/buffer.h"
#include "common/span.h"
#include "common/block-arena.h"
#include "common/vector.h"

namespace vir
{
/* a landingpad clause word with this bit is a filter: the low bits its type count, the next words its
   types' symbols + 1 (SPEC-vir.md 8.8); the clause count counts words */
inline constexpr uint32_t LANDINGPAD_FILTER = 0x80000000u;
/* frameaddr's level for the stack pointer at the function's entry (arm64 Windows) */
inline constexpr uint32_t frame_level_entry = UINT32_MAX;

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
    I64x2, /* 128-bit vectors (SPEC-vir.md 7.5; i8x16 is not in yet) */
    I16x8, /* only the operations SPEC-vir.md 7.5.1a lists (load, store, vsplat, vicmp, add, sub,
              and, or, xor, select, block parameters, asm and proj results) */
    I64x4, /* 256 bits, x86-64 with AVX2: load, store, block parameters and the x86 operation */
    I64x8, /* 512 bits, x86-64 with AVX-512BW: as I64X4 */
    Externref, /* WebAssembly's reference to a value of the host's: load and store of a whole slot, param, call,
                  ret, block parameters, `wasm` */
};
inline constexpr uint32_t type_count = 15;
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
inline bool type_is_vector(vir::Type ty)
{
    return ty >= vir::Type::F32x4 && ty <= vir::Type::I64x8; /* (enum order) */
}
/* a vector's lane type; a scalar's own */
inline vir::Type type_element(vir::Type ty)
{
    if (ty == vir::Type::I16x8)
        return vir::Type::I32; /* (no 16-bit scalar) */
    if (ty == vir::Type::I64x4 || ty == vir::Type::I64x8)
        return vir::Type::I64;
    if (ty == vir::Type::F32x4) {
        return vir::Type::F32;
    }
    if (ty == vir::Type::I32x4) {
        return vir::Type::I32;
    }
    if (ty == vir::Type::F64x2) {
        return vir::Type::F64;
    }
    if (ty == vir::Type::I64x2) {
        return vir::Type::I64;
    }
    return ty;
}
/* the integer vector with a vector's lane width (its mask), the float one; Type::Void for a scalar */
inline vir::Type type_vector_integer(vir::Type ty)
{
    if (ty == vir::Type::F32x4 || ty == vir::Type::I32x4) {
        return vir::Type::I32x4;
    }
    if (ty == vir::Type::F64x2 || ty == vir::Type::I64x2) {
        return vir::Type::I64x2;
    }
    if (ty == vir::Type::I64x4 || ty == vir::Type::I64x8) {
        return ty;
    }
    return vir::Type::Void;
}
inline vir::Type type_vector_float(vir::Type ty)
{
    if (ty == vir::Type::F32x4 || ty == vir::Type::I32x4) {
        return vir::Type::F32x4;
    }
    if (ty == vir::Type::F64x2 || ty == vir::Type::I64x2) {
        return vir::Type::F64x2;
    }
    return vir::Type::Void;
}

/* ---- 7.3, 8.1: opcodes ---- */
enum class Op : uint8_t {
    Nop = 0,
    Iconst = 1,
    Fconst = 2,
    Symaddr = 3,
    Slotaddr = 4,
    Labeladdr = 5,
    Bparam = 6,
    Param = 7,
    Proj = 8,
    Add = 10,
    Sub = 11,
    Mul = 12,
    Sdiv = 13,
    Udiv = 14,
    Srem = 15,
    Urem = 16,
    And = 17,
    Or = 18,
    Xor = 19,
    Shl = 20,
    Lshr = 21,
    Ashr = 22,
    Umulhi = 23,
    Smulhi = 24,
    Neg = 25,
    Not = 26,
    Clz = 27,
    Ctz = 28,
    Popcnt = 29,
    Bswap = 30,
    Ext = 31,
    Trunc = 32,
    Icmp = 33,
    Fcmp = 34,
    Select = 35,
    Fadd = 36,
    Fsub = 37,
    Fmul = 38,
    Fdiv = 39,
    Fneg = 40,
    Fabs = 41,
    Fsqrt = 42,
    Fext = 43,
    Ftrunc = 44,
    S2f = 45,
    U2f = 46,
    F2s = 47,
    F2u = 48,
    Bitcast = 49,
    Ptradd = 50,
    Psub = 51,
    P2i = 52,
    I2p = 53,
    Load = 54,
    Store = 55,
    Memcpy = 56,
    Memset = 57,
    Aload = 58,
    Astore = 59,
    Axchg = 60,
    Axadd = 61,
    Acas = 62,
    Afence = 63,
    Call = 64,
    VaStart = 65,
    VaArg = 66,
    Tlsaddr = 67,
    Asm = 68,
    Barrier = 69,
    Frameaddr = 70,
    Retaddr = 71,
    Fma = 9, /* (72-79 and 87-88 are vector operations) */
    /* vectors: add sub mul and or xor neg not, the f* operations, select, load and store take vector
	 * types as they are; a mask is an i32x4 whose lanes are 0 or -1 */
    Vsplat = 72,  /* a in every lane */
    Vseries = 73, /* lanes 0, 1, 2, ... */
    Vicmp = 74,
    Vfcmp =
        75, /* icmp's, fcmp's codes per lane: 0 or -1, in the integer vector of that lane width */
    Vbitsel = 76, /* per bit: a ? b : c */
    Vs2f = 77,    /* signed lanes to float of the same width */
    Vrev = 78,    /* the lanes in reverse order */
    Vreduce = 79, /* the lanes' sum (i32x4 -> i32, i64x2 -> i64) */
    Vinsert = 87,
    Vextract = 88, /* constant lane insert/extract */
    Br = 80,
    Brif = 81,
    Switch = 82,
    Ibr = 83,
    Asmgoto = 84,
    Ret = 85,
    Trap = 86,
    Crc32c64 = 89, /* update a CRC32C with eight low-to-high bytes */
    /* exceptions (SPEC-vir.md 8.8) */
    Invoke = 90, /* a call with two successors: normal, unwind (a terminator) */
    Resume = 91, /* continue unwinding with the exception (a terminator) */
    Unwind =
        122, /* a resume that has the selector too, for a function that may be inlined */
    Landingpad =
        92, /* a landing pad's first instruction: multi (exception ptr, selector i32) */
    Ehtypeid = 93, /* the selector of a catch clause's type (i32) */
    X86 = 94,      /* an x86 instruction on vectors: c says which */
    Prefetch = 96, /* x86-64: prefetch the line at a; b says which */
    X86Dot = 95,   /* vpdpbusd: a plus the byte products of b and c */
    X86Gather =
        97, /* x86-64: the lanes at b + a[i] * scale, the scale in the flags */
    /* IEEE half precision (_Float16) in an i32's low 16 bits (SPEC-vir.md 7.6) */
    Hext = 98,   /* the half in a, exactly as an f32 or f64 */
    Htrunc = 99, /* the f32 or f64 a rounded to a half, in an i32 */
    Alloca =
        100, /* a bytes on the stack (rounded up to 16), below everything allocated so far; their address */
    Stacksave = 101, /* the stack pointer, for a later stackrestore */
    Stackrestore =
        102, /* the stack pointer back to a stacksave's: frees what alloca took since */
    Setjmp =
        103, /* __builtin_setjmp: the frame, the resume address and sp to the buffer at a; 0, or 1
                when __builtin_longjmp comes back (every register then lost) */
    Longjmp = 104, /* __builtin_longjmp to the buffer at a (a terminator) */
    Hint =
        107, /* arm64: the hint or barrier instruction word a (nop, yield, wfe, wfi, sev, sevl,
                clrex, isb, dmb, dsb); memory as a barrier */
    Fpcontrol =
        106, /* the floating-point control register (arm64 FPCR), port::file_read_bytes(__builtin_flt_rounds) */
    Debugtrap =
        105, /* a breakpoint execution may resume after (a: its immediate; arm64 brk #a, x86 int3) */
    Rotl =
        109, /* a rotated left by b, a constant in 1 .. width - 1 (the rotate-form pass) */
    X87 =
        108, /* x86-64's x87 long double, in 16-byte objects at addresses (SPEC-vir.md 7.6.3); c: VIR_X87_* */
    Vconst =
        110, /* x86-64: a constant vector: a is [its 32-bit words, low first] in extra */
    Vshuffle =
        111, /* x86-64: 16 bytes of a and b; c is [the 16 choices, 4 to a word] in extra:
                0-31 a byte of a then b, 32 zero (include/vir/byte-shuffle.h) */
    Vjoin =
        112, /* x86-64: a vector of 32 or 64 bytes: a its low half, b its high one */
    Vhalf =
        113, /* x86-64: the low (b 0) or high (b 1) half of the wider vector a */
    Fmin = 114, /* x86-64: a < b ? a : b (b where equal or unordered) */
    Fmax = 115, /* x86-64: a > b ? a : b (b where equal or unordered) */
    Umulwide =
        116, /* x86-64: the unsigned 128-bit product of a and b: proj 0 its low half, 1 its high */
    Vf2s = 117,   /* float lanes to signed i32 ones, toward zero */
    Vwiden = 118, /* the 8 bytes of an f64, each zero-extended to an i16 lane */
    Vnarrow =
        119, /* i16 lanes, signed, clamped to 0..255: the 8 bytes of an f64 */
    X86GatherMask =
        120, /* x86-64: x86gather of the lanes whose sign bit in c is set, the others 0 */
    Suspend =
        121, /* returns; the next call goes on in block a (a terminator; SPEC-vir.md 8.9) */
    X86MaskLoad =
        123, /* x86-64: the lanes of the vector at a that the bits of c name, b's in the others */
    X86MaskStore =
        124, /* x86-64: the lanes of b that the bits of c name, stored at a */
    Wasm =
        125, /* WebAssembly with simd128: the instruction c names (arch/wasm/vector-operators.h) */
    Wasmeffect =
        126, /* WebAssembly: ... that traps or has an effect, or has three operands; the flags name it */
    Addc =
        127, /* x86-64: a + b + c, c the i32 0 or 1 that a word before carried */
    Subb =
        128, /* x86-64: a - b - c, c the i32 0 or 1 that a word before borrowed */
    Carry =
        129, /* x86-64: whether the add, sub, addc or subb a, right in front of it, carried or borrowed */
    Data =
        130, /* the address of constant 32-bit words that the instruction has itself: f->extra[a] is their number, and they follow */
    Isconst =
        131, /* __builtin_constant_p of a: 1 where it is a constant when constant-questions looks */
    Objsize =
        132, /* the bytes from a to the end of its object; b: OBJECT_SIZE_LEAST */
    TargetFirst = 144, /* 144-255: target instructions introduced by lowering */
};
inline constexpr uint32_t op_count = 256;
/* the words of a `data` */
inline constexpr uint32_t DATA_WORDS_MAX = 512;
/* byte `at` of them (little-endian), and that byte written; list: their count, then the words */
constexpr uint8_t data_byte(const uint32_t *list, uint64_t at)
{
    return static_cast<uint8_t>(list[1 + at / 4] >> (at % 4 * 8));
}
constexpr void data_byte_set(uint32_t *list, uint64_t at, uint8_t byte)
{
    list[1 + at / 4] |= uint32_t{byte} << (at % 4 * 8); /* (it was 0) */
}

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
/* bit 2: the only piece is the second word of the object, whose first is
   padding (x86-64 System V: no class): where it is on the stack */
inline constexpr uint32_t GROUP_SECOND_WORD = 4;
/* bit 3: WebAssembly with simd128: the only piece is a vector, one v128 (a
   v128 piece without this flag is two i64) */
inline constexpr uint32_t GROUP_SIMD = 8;
/* bit 4: a memory group or result that is a vector (256 bytes) or predicate
   (32) of Arm's SVE, which the target passes in a z or p register.  The
   call gives the argument's object away: nothing reads it after the call */
inline constexpr uint32_t GROUP_SCALABLE = 16;
inline constexpr uint32_t SCALABLE_VECTOR_BYTES = 256;
inline constexpr uint32_t SCALABLE_PREDICATE_BYTES = 32;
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

/* objsize's b: of several objects the smallest, and 0 where none is known (else the largest, -1) */
inline constexpr uint32_t OBJECT_SIZE_LEAST = 1;

/* ---- 7.2: instruction flags ---- */
inline constexpr int
    VirInsnFlagNsw = 1,
    VirInsnFlagNuw = 2,      /* add sub mul shl neg */
    VirInsnFlagExact = 4,    /* sdiv udiv lshr ashr */
    VirInsnFlagNz = 8,       /* clz ctz */
    VirInsnFlagInb = 16,     /* ptradd: reserved, 0 */
    VirInsnFlagLowHalf = 16, /* icmp in x86-64's lowering: of the low 32 bits */
    VirInsnFlagSignals =
        16,            /* fcmp: olt ole ogt oge raise "invalid" for any NaN */
    VirInsnFlagMs = 4, /* load, ext: sign-extend */
    VirInsnFlagLowLane =
        4, /* store in x86-64's lowering: of a vector's low lane, as wide as the flags say */
    /* x86dot: a plus b times c lane by lane in float, fused (vfmadd231ps),
       not vpdpbusd */
    VirInsnFlagDotFma = 1,
    VirInsnFlagDotBlend =
        2, /* x86dot: vblendvps: b where the sign bit of c is set, else a */
    /* x86dot: vblendmps (_PS) or vpblendmd (_D) by the low 16 bits of the i32 c:
       b where a bit is set, else a */
    VirInsnFlagDotMaskBlendPs = 4, VirInsnFlagDotMaskBlendD = 8,
    VirInsnFlagDotPermi2pd = 16,
    VirInsnFlagDotPermi2d = 32, /* ... of dwords, a the indices */
    VirInsnFlagDotBlendPd = 64, /* vblendvpd: _BLEND of qwords */
    /* x86dot: vpternlogd: each bit the bit of the table in bits 8 to 15 that
       a's, b's and c's bits number, a's the highest */
    VirInsnFlagDotTernary = 128,
    /* x86dot of DotMaskBlendD, DotPermi2d, DotCompress or DotExpand: the lanes
       are of 1, 2 or 8 bytes, not 4 */
    VirInsnFlagDotBytes = 1 << 8, VirInsnFlagDotWords = 2 << 8,
    VirInsnFlagDotQwords = 3 << 8, VirInsnFlagDotLanes = 3 << 8,
    /* x86dot: a with b's lanes that the mask c names side by side at its foot
       (vpcompress), or with b's first lanes where c names them (vpexpand) */
    VirInsnFlagDotCompress = 1 << 10, VirInsnFlagDotExpand = 1 << 11,
    /* ... with _FMA, whose lanes bits 8-9 say (doubles: _QWORDS): the product, the addend negated */
    VirInsnFlagDotFmaNegativeProduct = 1 << 10,
    VirInsnFlagDotFmaNegativeAddend = 1 << 11,
    /* x86gather, x86gathermask: the scale's log2 in the low two bits; lanes of 8 bytes, not 4; the instruction
       of floats */
    VirInsnFlagGatherScale = 3, VirInsnFlagGatherQwords = 4,
    VirInsnFlagGatherFloats = 8,
    /* param: the caller extended a scalar of 1 or 2 bytes to 32 bits, with its sign under Ms;
       ret: the caller reads no more than the low 1 or 2 bytes of the one value */
    VirInsnFlagNarrowByte = 1, VirInsnFlagNarrowHalf = 2,
    /* param: a pointer that is not null (a reference); bits 4-7: the log2 of its alignment */
    VirInsnFlagNonnull = 0x100,
    /* i2p: based on the exposed set, also when the integer is a pointer's address (SPEC-vir 6.7) */
    VirInsnFlagExposed = 1,
    /* aload, astore: atomic, and no order between it and other accesses is asked for; astore: what
       was written before it is seen by who reads it, and no more (neither: sequentially consistent) */
    VirInsnFlagRelaxed = 4, VirInsnFlagRelease = 8,
    VirInsnFlagVol = 0x100, /* load store atomics: volatile */
    VirInsnFlagCopyVolatile =
        0x1000, /* memcpy: both sides volatile, whose bit 8 is an alignment's */
    VirInsnFlagCallNoreturn = 1, VirInsnFlagCallPure = 2,
    VirInsnFlagCallConst = 4,
    VirInsnFlagCallMusttail = 8, /* lowered as a jump out of the function */
    /* a new-expression's allocation, whose result is not null, or (with no result) a
       delete-expression's deallocation: with nothing else between them that needs the memory
       both may be left out (C++ [expr.new]/13) */
    VirInsnFlagCallAllocation = 16, VirInsnFlagLikely = 1,
    VirInsnFlagUnlikely = 2, /* brif */
    /* br: the back edge of a source loop whose condition is not constant, in a language that
       lets such a loop be taken to end if it has no effect (C11 6.8.5p6, C++ [intro.progress]) */
    VirInsnFlagFinite = 4,
    VirInsnFlagUnreachable =
        1, /* trap: the program does not come here ([expr.unreachable]) */
    VirInsnFlagNegp = 1,
    VirInsnFlagNegc = 2, /* fma: the product, the addend negated */
    /* fma: of a product and a sum of the source, which may be computed apart again */
    VirInsnFlagContracted = 4;
/* load store atomics: bits 0-1 log2 width, 4-7 log2 alignment (param has the alignment too) */
/* a load's operand c (SPEC-vir 7.2): how many low bits of the value are 0, and
   how many low bits it is of, those above being 0 (0: not said) */
struct LoadFacts {
    uint32_t zeros = 0, bits = 0;
};
constexpr LoadFacts load_facts(uint32_t c)
{
    return {.zeros = c & 0xff, .bits = c >> 8};
}
constexpr uint32_t load_operand(LoadFacts facts)
{
    return facts.zeros | facts.bits << 8;
}

constexpr uint8_t insn_width_log2(uint32_t flags)
{
    return flags & 3;
}
constexpr uint8_t insn_align_log2(uint32_t flags)
{
    return (flags >> 4) & 15;
}
/* memcpy: the source's */
constexpr uint8_t insn_source_align_log2(uint32_t flags)
{
    return (flags >> 8) & 15;
}
/* Op::Barrier's flags: what it holds besides ordering memory accesses */
enum class BarrierKind : uint16_t {
    Compiler = 0, /* nothing (an empty asm) */
    Int3 = 1,     /* x86-64 int3 */
    Ud2 = 2,      /* x86-64 ud2, not a terminator */
    Pause = 3,    /* x86-64 pause */
    Nop = 4,      /* nop */
};
/* a Op::Barrier's kind, from its flags */
inline constexpr vir::BarrierKind barrier_kind(uint32_t flags)
{
    return static_cast<vir::BarrierKind>(flags);
}
/* their names in VIR text, by kind ("" for BarrierKind::Compiler) */
inline constexpr const char *barrier_kind_names[] = {"", "int3", "ud2", "pause",
                                                     "nop"};

/* ---- 3.2, 3.3, 3.4: flags of blocks, slots, functions ---- */
inline constexpr int
    VirBlockFlagLoop = 1,
    VirBlockFlagAddr = 2, VirBlockFlagCold = 4,
    VirBlockFlagLpad =
        8, /* a landing pad: reached by unwind edges only (8.8) */
    VirBlockFlagShort =
        16, /* a loop's header: few rounds, the rest of a loop that takes several at a time */
    VirBlockFlagWideRest =
        32; /* such a loop left by vectors wider than 128 bits: up to a wide vector of rounds or more */
inline constexpr int
    VirSlotFlagParam = 1,
    VirSlotFlagExposed = 2,
    /* a debugger's or __builtin_setjmp's local: it stays memory, written and read as the
       source does (no promotion, forwarding or dead-store removal) */
    VirSlotFlagPinned = 4,
    /* written before its frame range was handed out (a copy into it was retargeted,
       aggregate-copy): it does not take its hint as its own object (6.4b) */
    VirSlotFlagEarly = 8,
    /* what the object's type holds, for the stack protector (SPEC-vir.md 6.4c): an array of eight
       characters or more; any array */
    VirSlotFlagBuffer = 16, VirSlotFlagArray = 32;
/* ... of an array of that many bytes; characters: of one byte each */
constexpr uint32_t slot_holds_array(uint64_t bytes, bool characters)
{
    constexpr uint64_t BUFFER_MIN = 8; /* (LLVM's ssp-buffer-size) */
    return characters && bytes >= BUFFER_MIN
               ? VirSlotFlagArray | VirSlotFlagBuffer
               : VirSlotFlagArray;
}
inline constexpr int
    VirFunctionFlagNofp = 1,
    VirFunctionFlagFenv = 2, VirFunctionFlagNullinvalid = 4,
    VirFunctionFlagVariadic = 8, VirFunctionFlagNoreturn = 16,
    VirFunctionFlagLocal =
        32, /* the symbol is local to the unit (text form: `local`) */
    VirFunctionFlagExposure =
        64, /* VIR_SLOT_FLAG_EXPOSED of every slot is valid (computed by `mem`, checked by M1) */
    VirFunctionFlagEh =
        128; /* has a personality routine (personality): may invoke, have landing pads, resume (8.8) */
enum class Target : uint32_t {
    None,
    X8664linux,
    A64Linux,
    A64Darwin,
    /* arm64 Windows: AAPCS64, but a variadic function's arguments are all
       integer words and its va_list is a pointer (doc/PLAN-win-arm64.md) */
    A64Windows,
    Wasm32,
    Wasm64
};
inline constexpr uint32_t target_count = 7;
/* WebAssembly: no registers (a value is a local), structured control flow */
constexpr bool target_is_wasm(Target target)
{
    return target == Target::Wasm32 || target == Target::Wasm64;
}

inline constexpr uint32_t BLOCK_NONE = 0xffffffffu;

/* The analyses a function has computed and that nothing has invalidated since.  vir_cfg_build and
 * vir_dominators_build are the getters: they return at once when their bit is set and compute otherwise.
 * Whatever changes blocks or edges calls vir_analyses_invalidate (construction does). */
inline constexpr int VirValidCfg = 1, VirValidDom = 2;

/* icmp's condition codes, the low four bits of its flags (SPEC-vir.md 6) */
enum class IntCondition : uint32_t {
    Eq = 0,
    Ne = 1,
    Slt = 2,
    Sle = 3,
    Sgt = 4,
    Sge = 5,
    Ult = 6,
    Ule = 7,
    Ugt = 8,
    Uge = 9
};
/* the condition of b ? a that a ? b has */
constexpr IntCondition int_condition_swapped(IntCondition condition)
{
    switch (condition) {
    case IntCondition::Slt:
        return IntCondition::Sgt;
    case IntCondition::Sle:
        return IntCondition::Sge;
    case IntCondition::Sgt:
        return IntCondition::Slt;
    case IntCondition::Sge:
        return IntCondition::Sle;
    case IntCondition::Ult:
        return IntCondition::Ugt;
    case IntCondition::Ule:
        return IntCondition::Uge;
    case IntCondition::Ugt:
        return IntCondition::Ult;
    case IntCondition::Uge:
        return IntCondition::Ule;
    default:
        return condition;
    }
}
/* the condition that holds when this one does not */
constexpr IntCondition int_condition_inverted(IntCondition condition)
{
    using enum IntCondition;
    constexpr std::array inverted = {Ne,  Eq,  Sge, Sgt, Sle,
                                     Slt, Uge, Ugt, Ule, Ult};

    return inverted[std::to_underlying(condition)];
}
/* icmp in's condition */
inline IntCondition int_condition(const struct Insn *in);

/* ---- 3: the records ---- */
struct Insn {
    vir::Op op;
    vir::Type type; /* of the result */
    uint16_t flags; /* per-op flags (7.2) */
    uint32_t a, b,
        c; /* per op: a value, an immediate, a table index or an extra offset */
};
static_assert(sizeof(vir::Insn) == 16, "vir_ins is 16 bytes (SPEC-vir.md 3.1)");

inline IntCondition int_condition(const vir::Insn *in)
{
    return static_cast<IntCondition>(in->flags & 15u);
}

/* the alias tag of a load (operand b) or a store (operand c), 0 for any other
   instruction (SPEC-vir.md 7.2) */
inline uint32_t access_tag(const vir::Insn *in)
{
    if (in->op == vir::Op::Load)
        return in->b;
    if (in->op == vir::Op::Store)
        return in->c;
    return 0;
}

/* whether accesses with alias tags a and b may touch the same bytes: tag 0 is any
   object, two different nonzero tags are objects of different types, which cannot
   overlap (SPEC-vir.md 7.2) */
inline bool may_alias(uint32_t a, uint32_t b)
{
    return a == 0 || b == 0 || a == b;
}

struct Block {
    uint32_t first, insn_count; /* instructions [first, first+n) */
    uint16_t parameter_count; /* the first nparam instructions are Op::Bparam */
    uint16_t
        flags; /* VIR_BLOCK_FLAG_LOOP header, VIR_BLOCK_FLAG_ADDR address taken, VIR_BLOCK_FLAG_COLD */
    uint16_t depth; /* loop nesting, 0 outside loops */
    uint16_t pad;
    uint32_t predecessor_first,
        predecessor_count; /* predecessors: extra[pred .. pred+npred), block ids; valid after vir_cfg_build */
    uint32_t
        immediate_dominator; /* immediate dominator (block 0: itself); vir::BLOCK_NONE if unreachable; valid after vir_dominators_build */
    uint32_t preorder,
        preorder_last; /* dominator-tree preorder number and the largest one in the subtree (22.5) */
};
static_assert(sizeof(vir::Block) == 36, "vir_blk is 36 bytes");

struct Slot {
    uint64_t size;
    uint32_t align; /* power of two */
    uint32_t
        flags; /* VIR_SLOT_FLAG_PARAM incoming memory argument, VIR_SLOT_FLAG_EXPOSED (computed, 6.4) */
    int64_t hint; /* frame offset the builder proposes; INT64_MIN: none */
};
static_assert(sizeof(vir::Slot) == 24, "vir_slot is 24 bytes");

/* 22.7: a run of instructions with one source location (loc: the compiler's id) */
struct Location {
    uint32_t first; /* first instruction index of the run */
    uint32_t source_location;
};

/* PLAN-debuginfo D5a: from instruction `before` on, the source variable `variable` (the
   compiler's id) has value `value`, or the constant `constant` when value is 0 and constant.op is
   not Nop; both empty: no value (optimized out).  A side table, not instructions: no use count or
   pass sees it, so -g cannot change the code.  Sorted by before (equal ones in the order made: the
   last wins); before is a block's instruction that is not a parameter. */
struct DebugValue {
    uint32_t before;
    uint32_t variable;
    uint32_t value;
    uint32_t sequence; /* debug_values_sort's */
    vir::Insn constant;
};
static_assert(sizeof(vir::DebugValue) == 32, "a debug value is 32 bytes");
/* constant.flags of a debug value whose constant is a slotaddr: the variable is the memory at
   that address (a local left in its slot), not the address (D5b) */
inline constexpr uint16_t VIR_DEBUG_VALUE_MEMORY = 1;
/* constant.flags of a debug value that has a value: the variable is its low 32 bits, so the
   value may lose the others (not in the text form) */
inline constexpr uint16_t VIR_DEBUG_VALUE_LOW32 = 2;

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
    vir::DebugValue *debug_values;
    uint32_t debug_value_count;
    /* the table was full: no variable has a value (debug_value_push) */
    bool debug_values_dropped;
    uint32_t *
        scratch; /* per value: scratch for the running pass, undefined between passes */
    uint32_t
        valid; /* VIR_VALID_*: the analyses whose results in blk[] are current (vir_analyses_invalidate) */
    bool
        has_loops; /* an edge goes to its own block or an earlier one; valid after vir_cfg_build */

    /* the block_count elements at blocks */
    auto blocks_range() const
    {
        return common::vspan(blocks, block_count);
    }
};

/* ---- a switch's cases (SPEC 6: extra[c] = n, then per case lo, hi, block; an i64 selector's
   bounds are two words each, low first) ---- */
/* (a lowering that looks through `p2i` has the pointer itself as the selector: the bounds are an i64's) */
inline bool switch_is_wide(vir::Type selector_type)
{
    return selector_type != vir::Type::I32;
}

inline uint32_t switch_stride(vir::Type selector_type)
{
    if (switch_is_wide(selector_type))
        return 5;
    return 3;
}

struct SwitchCase {
    uint64_t lo, hi; /* inclusive */
    uint32_t block;
};

inline uint32_t switch_count(const vir::Function *f, const vir::Insn *in)
{
    return f->extra[in->c];
}

inline vir::SwitchCase switch_case_get(const vir::Function *f,
                                       const vir::Insn *in, uint32_t k)
{
    vir::SwitchCase r{};
    const bool wide = vir::switch_is_wide(f->insns[in->a].type);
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
    int selected = 0;
    if (wide) {
        selected = 4;
    } else {
        selected = 2;
    }
    r.block = w[selected];
    return r;
}

/* the block switch `in` goes to with this selector, whose bits above its type do not count */
inline uint32_t switch_target(const vir::Function *f, const vir::Insn *in,
                              uint64_t value)
{
    if (!vir::switch_is_wide(f->insns[in->a].type))
        value = static_cast<uint32_t>(value);
    for (uint32_t k = 0; k < vir::switch_count(f, in); k++) {
        const vir::SwitchCase one = vir::switch_case_get(f, in, k);
        if (value >= one.lo && value <= one.hi)
            return one.block;
    }
    return in->b;
}

/* The lowerings' rule for a jump table: six cases or more, a span under 4096 that the cases
   fill to at least a quarter (a range counts at most 64).  The table may wrap past the top of
   the selector's type: it starts after the largest gap between the cases, which for
   switch (c) { case -1: case 0: ... } (EOF and the bytes, as clang's signed range -1..255) is
   the one across zero, since the index is (selector - *low) in the selector's width.  *low and
   *span: the table's first value and its last minus its first (in that width); *first: the
   case it starts with (the cases after it, then those before, in table order). */
inline bool switch_is_dense(const vir::Function *f, const vir::Insn *in,
                            uint64_t *low, uint64_t *span,
                            uint32_t *first = nullptr)
{
    uint32_t n = vir::switch_count(f, in);
    uint64_t lo = 0, sp = 0, count = 0;
    uint32_t start = 0;

    if (n) {
        uint64_t mask = ~uint64_t{0};
        if (!vir::switch_is_wide(f->insns[in->a].type))
            mask = 0xffffffffu;
        lo = vir::switch_case_get(f, in, 0).lo;
        sp = vir::switch_case_get(f, in, n - 1).hi - lo;
        /* (the widest gap between neighbours; the table across it is shorter when it is
           wider than the gap that wraps from the last case to the first) */
        uint64_t widest = 0;
        for (uint32_t k = 1; k < n; k++) {
            uint64_t gap = vir::switch_case_get(f, in, k).lo -
                           vir::switch_case_get(f, in, k - 1).hi;
            if (gap > widest) {
                widest = gap;
                start = k;
            }
        }
        uint64_t around = (lo - vir::switch_case_get(f, in, n - 1).hi) & mask;
        if (start && widest > around) {
            lo = vir::switch_case_get(f, in, start).lo;
            sp = (vir::switch_case_get(f, in, start - 1).hi - lo) & mask;
        } else {
            start = 0;
        }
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
    if (first)
        *first = start;
    return n >= 6 && sp < 4096 && sp + 1 <= 4 * count;
}

/* The jump table's entries in order: for the entry at `entry` (its value low + entry), the
   case it goes to, or -1 for the default.  *cursor starts at 0 and only moves forward, so a
   table costs one pass over the cases. */
inline int32_t switch_table_case(const vir::Function *f, const vir::Insn *in,
                                 uint32_t first, uint64_t low, uint64_t entry,
                                 uint32_t *cursor)
{
    uint32_t n = vir::switch_count(f, in);
    uint64_t mask = ~uint64_t{0};
    if (!vir::switch_is_wide(f->insns[in->a].type))
        mask = 0xffffffffu;
    while (*cursor < n) {
        uint32_t k = (first + *cursor) % n;
        vir::SwitchCase c = vir::switch_case_get(f, in, k);
        if (((c.hi - low) & mask) >= entry)
            break;
        ++*cursor;
    }
    if (*cursor == n)
        return -1;
    uint32_t k = (first + *cursor) % n;
    if (((vir::switch_case_get(f, in, k).lo - low) & mask) <= entry)
        return static_cast<int32_t>(k);
    return -1;
}

/* ---- 9: signatures ---- */
inline constexpr int VirGroupNone = 0, VirGroupReg = 1, VirGroupMem = 2,
                     VirGroupSret = 3;
inline constexpr int
    VirClassNone = 0,
    VirClassInt = 1, VirClassF32 = 2, VirClassF64 = 3,
    /* a vector of 16, 32 or 64 bytes in one vector register (SysV's
       __m128, __m256, __m512) */
    VirClassV128 = 4, VirClassV256 = 5, VirClassV512 = 6,
    VirClassExternref = 7; /* piece classes; 0 is an unused slot */
constexpr uint8_t group_kind(uint32_t word0)
{
    return word0 & 15;
}
constexpr uint8_t group_piece_count(uint32_t word0)
{
    return (word0 >> 4) & 15;
}
/* (pieces 4 to 7 have piece 3's class) */
constexpr uint8_t group_class(uint32_t word0, uint32_t piece)
{
    return (word0 >> (8 + 4 * (piece > 3 ? 3 : piece))) & 15;
}
constexpr uint8_t group_flags(uint32_t word0)
{
    return static_cast<uint8_t>(word0 >> 24);
}
constexpr uint32_t group_size(uint32_t word1)
{
    return word1 & 0x0fffffffu;
}
constexpr uint8_t group_align_log2(uint32_t word1)
{
    return static_cast<uint8_t>(word1 >> 28);
}
/* bit 0 of the flags: an unnamed (variadic) argument */
inline constexpr uint32_t GROUP_UNNAMED = 1;
/* `param` group index of the result group (SRET pointer) */
inline constexpr uint32_t GROUP_RESULT = 0xffff;
constexpr uint32_t signature_header(uint32_t groups, bool variadic)
{
    return groups | static_cast<uint32_t>(variadic) << 16;
}
constexpr uint32_t signature_group_count(uint32_t header)
{
    return header & 0xffffu;
}
constexpr bool signature_is_variadic(uint32_t header)
{
    return ((header >> 16) & 1) != 0;
}
/* bit 17: x86-64, Microsoft's convention (ms_abi, or Windows x64's own) */
inline constexpr uint32_t SIGNATURE_MS = 1u << 17;
inline constexpr bool signature_is_ms(uint32_t w)
{
    return ((w >> 17) & 1) != 0;
}
/* bit 18: clang's preserve_none: other argument registers, and the callee keeps
   the frame pointer only */
inline constexpr uint32_t SIGNATURE_PRESERVE_NONE = 1u << 18;
inline constexpr bool signature_preserves_none(uint32_t w)
{
    return ((w >> 18) & 1) != 0;
}
/* word 0 of a group: kind, n pieces (1 to 8), classes c[0..3] (c[3] also
   that of pieces 4 to 7), flags */
constexpr uint32_t group_word0(uint32_t kind, uint32_t pieces, uint32_t c0,
                               uint32_t c1, uint32_t c2, uint32_t c3,
                               uint32_t flags)
{
    return kind | pieces << 4 | c0 << 8 | c1 << 12 | c2 << 16 | c3 << 20 |
           flags << 24;
}
constexpr uint32_t group_word1(uint32_t size, uint32_t align_log2)
{
    return size | align_log2 << 28;
}

/* ---- 18: limits ---- */
/* (each thread reserves tables for the largest function: the code generators take
   2^22 records and labels on x86-64, 2^24 records on arm64) */
inline constexpr uint32_t MAX_INS = 1u << 24;
inline constexpr uint32_t MAX_BLK = 1u << 21;
inline constexpr uint32_t MAX_SLOT = 1u << 22;
inline constexpr uint32_t MAX_EXTRA = 1u << 25;
inline constexpr uint32_t MAX_LOC = 1u << 24;
inline constexpr uint32_t MAX_DEBUG_VALUE = 1u << 22;
/* (the constant table has 2^24 entries) */
inline constexpr uint32_t MAX_CONST = 1u << 23;
inline constexpr uint32_t MAX_SWITCH = 1u << 20;
/* a block's parameters (vir_block.parameter_count is 16 bits) */
inline constexpr uint32_t MAX_BPARAM = 65535;

/* ---- the opcode table: what the printer, the parser and the verifier read ---- */
/* the values are constexpr calls: every enumerator is initialised */
inline constexpr int // NOLINT(readability-enum-initial-value)
    VirTypeMaskV = vir::type_bit(vir::Type::Void),
    VirTypeMaskI32 = vir::type_bit(vir::Type::I32),
    VirTypeMaskI64 = vir::type_bit(vir::Type::I64),
    VirTypeMaskF32 = vir::type_bit(vir::Type::F32),
    VirTypeMaskF64 = vir::type_bit(vir::Type::F64),
    VirTypeMaskPtr = vir::type_bit(vir::Type::Ptr),
    VirTypeMaskMulti = vir::type_bit(vir::Type::Multi),
    VirTypeMaskI = vir::VirTypeMaskI32 | vir::VirTypeMaskI64,
    VirTypeMaskF = vir::VirTypeMaskF32 | vir::VirTypeMaskF64,
    VirTypeMaskAny =
        vir::VirTypeMaskI | vir::VirTypeMaskF | vir::VirTypeMaskPtr,
    VirTypeMaskF32x4 = vir::type_bit(vir::Type::F32x4),
    VirTypeMaskI32x4 = vir::type_bit(vir::Type::I32x4),
    VirTypeMaskF64x2 = vir::type_bit(vir::Type::F64x2),
    VirTypeMaskI64x2 = vir::type_bit(vir::Type::I64x2),
    VirTypeMaskI16x8 = vir::type_bit(vir::Type::I16x8),
    VirTypeMaskI64x4 = vir::type_bit(vir::Type::I64x4),
    VirTypeMaskI64x8 = vir::type_bit(vir::Type::I64x8),
    VirTypeMaskExternref = vir::type_bit(vir::Type::Externref),
    VirTypeMaskWide = vir::VirTypeMaskI64x4 | vir::VirTypeMaskI64x8,
    VirTypeMaskVi = vir::VirTypeMaskI32x4 | vir::VirTypeMaskI64x2,
    VirTypeMaskVf = vir::VirTypeMaskF32x4 | vir::VirTypeMaskF64x2,
    VirTypeMaskVec = vir::VirTypeMaskVi | vir::VirTypeMaskVf;
inline constexpr int        /* operand kinds (a, b, c) */
    VirOperandKindNone = 0, /* must be 0 */
    VirOperandKindT = 1,    /* a value of the result's type */
    VirOperandKindI = 2,    /* a value, i32 or i64 */
    VirOperandKindI32 = 3, VirOperandKindI64 = 4, VirOperandKindPtr = 5,
    VirOperandKindF32 = 6, VirOperandKindF64 = 7,
    VirOperandKindF = 8,   /* a value, f32 or f64 */
    VirOperandKindAny = 9, /* a value of any type but void and multi */
    VirOperandKindX = 10,  /* icmp: i32, i64 or ptr, both the same */
    VirOperandKindFp = 11, /* fcmp: f32 or f64, both the same */
    VirOperandKindVi =
        12, /* the integer vector with the result's lane width (a mask; vs2f's operand) */
    VirOperandKindI16x8 = 13, /* the vector of eight i16 (vnarrow) */
    VirOperandKindVf =
        14, /* the float vector with the result's lane width (vfcmp) */
    VirOperandKindElem = 15, /* a value of the result's lane type (vsplat) */
    VirOperandKindVred =
        16, /* the integer vector whose lanes have the result's type (vreduce) */
    VirOperandKindVlanes =
        17, /* vector whose element type is the scalar result */
    VirOperandKindVnarrow =
        18,                   /* a vector of half the result's bytes (vjoin) */
    VirOperandKindVwide = 19, /* a vector of twice the result's bytes (vhalf) */
    VirOperandKindMulti = 20, /* a value of type multi (proj) */
    VirOperandKindBitc =
        21, /* bitcast: i32 for f32, f32 for i32, i64 for f64, f64 for i64 */
    VirOperandKindImm = 22, /* an immediate */
    VirOperandKindBlk = 23, /* a block id */
    VirOperandKindExt = 24, /* an extra offset */
    VirOperandKindSig = 25, /* an extra offset of a signature (call) */
    VirOperandKindGrp = 26, /* an extra offset of one argument group (va_arg) */
    VirOperandKindTpl = 27, /* an asm template id */
    VirOperandKindSymref = 28, /* a unit symbol (tlsaddr) */
    VirOperandKindConstv =
        29;          /* a value that must be an iconst (memcpy, memset size) */
inline constexpr int /* effects, 7.3 */
    VirEffectP = 1,
    VirEffectR = 2, VirEffectW = 4, VirEffectU = 8, VirEffectC = 16,
    VirEffectT = 32, VirEffectA = 64, VirEffectF = 128,
    VirEffectUf = 256; /* U only when a UB flag is set (U*) */
inline constexpr int   /* text forms, 11.4 */
    VirFormStd = 0,
    VirFormNone = 1, VirFormCc = 2, VirFormExt = 3, VirFormLoad = 4,
    VirFormStore = 5, VirFormAtom = 6, VirFormMemcpy = 7, VirFormParam = 8,
    VirFormCall = 9, VirFormVaarg = 10, VirFormAsm = 11, VirFormAsmgoto = 12,
    VirFormBr = 13, VirFormSwitch = 14, VirFormIbr = 15, VirFormRet = 16,
    VirFormConst = 17, VirFormBparam = 18, VirFormTls = 19,
    VirFormVshuffle = 20,   /* `vshuffle v1, v2, n0, n1, ...` */
    VirFormVconst = 21,     /* `vconst w0, w1, ...` */
    VirFormData = 22,       /* `data w0, w1, ...` */
    VirFormInvoke = 23,     /* call's, then `-> bN unwind bM` */
    VirFormLandingpad = 24, /* `landingpad [cleanup] [catch @T | catch 0]...` */
    VirFormSymbol = 25,     /* `ehtypeid @T` */
    VirFormSuspend = 26;    /* `suspend bN` */
struct OpcodeInfo {
    const char *name; /* NULL: not an opcode */
    vir::Op op;
    uint8_t form;
    uint16_t type_mask;       /* allowed result types (TM_*) */
    uint8_t operand_kinds[3]; /* operand kinds of a, b, c */
    uint16_t flags_mask;      /* allowed flag bits (7.2); more bits must be 0 */
    uint16_t effects;         /* EF_* */
};
} // namespace vir
#include "vir/opcode-table.h"
namespace vir
{
/* op's row of the opcode table (a target opcode's row has no name) */
constexpr const vir::OpcodeInfo &opcode_info(vir::Op op)
{
    return opcode_table[std::to_underlying(op)];
}
/* whether op may read the floating-point environment or raise (SPEC 10.2): an F
   opcode, or an x86 operator, whose code VIR does not see (a divps raises as fdiv does) */
inline bool may_raise(vir::Op op)
{
    return (opcode_info(op).effects & vir::VirEffectF) || op == vir::Op::X86;
}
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
constexpr bool opcode_is_constant(vir::Op op)
{
    return op >= vir::Op::Iconst && op <= vir::Op::Labeladdr;
}
constexpr bool opcode_is_terminator(vir::Op op)
{
    return (op >= vir::Op::Br && op <= vir::Op::Trap &&
            vir::opcode_info(op).name) ||
           op == vir::Op::Invoke || op == vir::Op::Resume ||
           op == vir::Op::Unwind || op == vir::Op::Longjmp ||
           op == vir::Op::Suspend;
}
/* call and invoke (8.8): an invoke is a call that ends its block */
inline bool op_is_call(vir::Op op)
{
    return op == vir::Op::Call || op == vir::Op::Invoke;
}
/* the type the operand position fixes, or Type::Void when the text needs a `:type` suffix (11.5) */
vir::Type operand_type_fixed(vir::Op op, vir::Type ty, uint32_t k);
uint32_t type_size(vir::Type ty); /* bytes of a scalar type, 0 otherwise */
/* bytes of a vector's lane; of a scalar */
inline uint32_t type_lane_size(vir::Type ty)
{
    if (ty == vir::Type::I16x8)
        return 2; /* (its element is an i32) */
    return vir::type_size(vir::type_element(ty));
}
/* whether a value of type ty fits operand kind k of an instruction whose result is rty (T2) */
/* does an operand of kind k name a value (and not a block, an immediate or a list)? */
constexpr bool operand_kind_is_value(uint32_t k)
{
    return (k >= vir::VirOperandKindT && k <= vir::VirOperandKindBitc) ||
           k == vir::VirOperandKindConstv;
}
bool operand_type_fits(uint32_t k, vir::Type ty, vir::Type rty);

/* ---- the thread's memory (22.2, 22.3) ---- */
struct Context;
vir::Context *context_get();
/* while it lives, the thread builds functions in memory of their own: one may be built while another
   is not finished */
class ContextScope
{
  public:
    ContextScope();
    ~ContextScope();
    ContextScope(const ContextScope &) = delete;
    ContextScope &operator=(const ContextScope &) = delete;

  private:
    vir::Context *outer;
};
bool is_failed(); /* a limit (section 18) was exceeded; cleared by vir_function_begin */

/* ---- construction ---- */
void function_begin(vir::Function *f, vir::Target target, uint32_t sym,
                    uint32_t fl);
uint32_t constant_add(vir::Function *f, vir::Op op, vir::Type ty, uint32_t a,
                      uint32_t b, uint32_t c); /* hash-consed; 0 on failure */
uint32_t constant_raw_add(vir::Function *f, vir::Op op, vir::Type ty,
                          uint32_t a, uint32_t b,
                          uint32_t c); /* not unified (tests) */
uint32_t block_add(vir::Function *f, uint16_t fl);
uint32_t insn_add(vir::Function *f, vir::Op op, vir::Type ty, uint32_t fl,
                  uint32_t a, uint32_t b, uint32_t c);
uint32_t slot_add(vir::Function *f, uint64_t size, uint32_t align, uint32_t fl,
                  int64_t hint);
uint32_t extra_add(vir::Function *f, const uint32_t *w,
                   uint32_t n); /* offset of a copy of w[0..n); 0 on failure */
void location_add(vir::Function *f,
                  uint32_t loc); /* a run starting at the next instruction */
/* D5a: variable takes value v (0: none) from the next instruction on; a constant v is copied */
vir::DebugValue *debug_value_add(vir::Function *f, uint32_t variable,
                                 uint32_t v);
/* `value` as the last record: where it is, or null when the table is full.  Then the function
   compiles without the values of its variables: with later records missing, the ones there are
   would say values the variables no longer have. */
vir::DebugValue *debug_value_push(vir::Function *f,
                                  const vir::DebugValue &value);
/* instruction v is about to compute something else in place: a source variable that had its value
   has none any more (optimized out), not the new one */
void debug_values_forget(vir::Function *f, uint32_t v);
/* the record's value as an operand of the function as it is: a constant record's is 0 */
void debug_values_sort(
    vir::Function *f); /* by before, keeping the order of equal ones */

/* ---- analyses and the canonical form ---- */
bool cfg_build(
    vir::Function *
        f); /* blocks[].predecessor_first/predecessor_count (computed once until invalidated); false if a terminator's target is out of range */
bool dominators_build(
    vir::Function *
        f); /* blocks[].immediate_dominator/preorder/preorder_last (Cooper-Harvey-Kennedy), computed once until invalidated; needs vir_cfg_build */
/* stack colouring: slots whose lifetimes never overlap share storage.  offsets[s] is slot s's place
 * in one frame object of the size and alignment returned.  Param slots, those apart[s] marks and
 * exposed ones nothing is seen to use are not in it: alone[s] is 1, as for each slot of a function
 * too large to analyse. */
struct SlotsPacked {
    uint64_t size = 0;
    uint32_t align = 1;
};
SlotsPacked slots_pack(vir::Function *f, const uint8_t *apart,
                       uint64_t *offsets, uint8_t *alone);
inline void analyses_invalidate(
    vir::Function
        *f) /* blocks, edges or terminators changed: every analysis is stale */
{
    f->valid = 0;
}
/* the block that holds value v, no constant, of a canonical function: the blocks are in the order of their values */
inline uint32_t block_holding(const vir::Function *f, uint32_t v)
{
    uint32_t low = 0, high = f->block_count;

    while (high - low > 1) {
        const uint32_t middle = low + (high - low) / 2;

        if (f->blocks[middle].first <= v)
            low = middle;
        else
            high = middle;
    }
    return low;
}
inline bool block_dominates(const vir::Function *f, uint32_t a,
                            uint32_t b) /* a dominates b (reflexive) */
{
    return f->blocks[a].preorder <= f->blocks[b].preorder &&
           f->blocks[b].preorder <= f->blocks[a].preorder_last;
}
/* low32 has nins bytes: nonzero if every use needs only the low 32 bits.
 * ret32: the target ABI ignores the integer return value's high half. */
void demand_low32_compute(vir::Function *f, bool ret32, uint8_t *low32);
/* argument k of a call is an integer of at most 4 bytes in a register, whose upper half is not
   specified (false where the size is not known: `int` without one in the text form) */
bool argument_is_word(const vir::Function *f, const vir::Insn &call,
                      uint32_t k);
/* the bits of v that may be 1, of an i32 the low 32; all of them where nothing is known */
uint64_t value_possible_bits(const vir::Function *f, uint32_t v,
                             unsigned depth);
/* icmp's condition cc of two constants of type ty */
bool compare_constants(uint32_t cc, vir::Type ty, int64_t a, int64_t b);
/* v is shl.nsw.i32 followed by its signed widening; widening may precede scaling. */
bool sign_extend_shift_match(const vir::Function *f, uint32_t v,
                             unsigned *count);
/* how many operands read each value, in `count`, f->insn_count long */
void uses_count(const vir::Function *f, uint32_t *count);
void uses_count(
    const vir::Function *f,
    uint8_t
        *cnt); /* use count per value, saturating at 255; cnt has nins bytes */
/* the constant table again after constants were edited in place in a way that keeps them
   distinct (a slotaddr's slot renumbered): the function stays canonical */
void constants_rehash(vir::Function *f);
bool canon(
    vir::Function *f,
    bool reverse_postorder =
        false); /* 2.4; false (function unchanged) when it exceeds a limit or its graph is malformed */

/* iterating the value operands and the block references of an instruction */
struct OperandIterator {
    vir::Function *function;
    uint32_t *fields;    /* the instruction's a, with b and c behind it */
    uint32_t field_mask; /* of a, b and c: those still to yield */
    uint32_t base, count, stride; /* the extra words still to yield */
    uint32_t pos; /* 0 a, 1 b, 2 c, 3 an extra word: the word last returned */
};
/* The state is read when the iterator is made, so the instruction's fields
 * may be rewritten while it runs.  Values mode: every operand that is a
 * value (including the lists of call, br, ret, asm); blocks mode: every
 * block id (successors of a terminator, in operand order; labeladdr's) */
vir::OperandIterator operand_iterator_lists(vir::Function *f, vir::Insn *in,
                                            bool blocks);
/* index of the last real instruction of block b: what is in its range that is not a constant created inside it */
inline uint32_t block_terminator(const vir::Function *f, uint32_t b)
{
    const vir::Block *k = &f->blocks[b];

    for (uint32_t i = k->first + k->insn_count; i > k->first; i--)
        if (!vir::opcode_is_constant(f->insns[i - 1].op))
            return i - 1;
    return 0;
}
/* per opcode (a target's own shows no operand here): the fields that hold values (bits 0-2), blocks (bits 3-5), and
   OperandFieldsOnly when it has no list of extra words (made from the opcode table at compile time) */
inline constexpr uint8_t OperandFieldsOnly = 0x40;
/* ... and when it has no list of blocks */
inline constexpr uint8_t BlockFieldsOnly = 0x80;
constexpr std::array<uint8_t, 256> operand_field_masks_make()
{
    std::array<uint8_t, 256> m = {};

    for (uint32_t op = 0; op < m.size(); op++) {
        if (op >= std::to_underlying(vir::Op::TargetFirst)) {
            m[op] = OperandFieldsOnly | BlockFieldsOnly;
            continue;
        }
        for (int k = 0; k < 3; k++) {
            uint32_t kind = vir::opcode_table[op].operand_kinds[k];

            if (vir::operand_kind_is_value(kind))
                m[op] |= static_cast<uint8_t>(1u << k);
            if (kind == vir::VirOperandKindBlk)
                m[op] |= static_cast<uint8_t>(8u << k);
        }
        /* the opcodes operand_iterator_lists gives a list of extra words, or none at all */
        auto o = static_cast<vir::Op>(op);
        bool lists = o == vir::Op::Call || o == vir::Op::Ret ||
                     o == vir::Op::Invoke || o == vir::Op::Br ||
                     o == vir::Op::Asm || o == vir::Op::Asmgoto ||
                     o == vir::Op::Switch || o == vir::Op::Ibr;
        bool block_lists = o == vir::Op::Invoke || o == vir::Op::Asmgoto ||
                           o == vir::Op::Switch || o == vir::Op::Ibr;
        if (vir::opcode_table[op].name && !lists)
            m[op] |= OperandFieldsOnly;
        if (vir::opcode_table[op].name && !block_lists)
            m[op] |= BlockFieldsOnly;
    }
    return m;
}
inline constexpr auto operand_field_masks = operand_field_masks_make();
/* a, b and c, which stand side by side, by number */
inline uint32_t *operand_fields(vir::Insn *in)
{
    static_assert(offsetof(vir::Insn, b) == offsetof(vir::Insn, a) + 4 &&
                  offsetof(vir::Insn, c) == offsetof(vir::Insn, a) + 8);
    return reinterpret_cast<uint32_t *>(reinterpret_cast<char *>(in) +
                                        offsetof(vir::Insn, a));
}
inline vir::OperandIterator operand_iterator(vir::Function *f, vir::Insn *in,
                                             bool blocks)
{
    uint8_t mask = vir::operand_field_masks[std::to_underlying(in->op)];

    if (mask & (blocks ? vir::BlockFieldsOnly : vir::OperandFieldsOnly)) {
        if (blocks)
            mask >>= 3;
        return {.function = f,
                .fields = vir::operand_fields(in),
                .field_mask = mask & 7u};
    }
    if (in->op == vir::Op::Br && in->a < f->block_count &&
        !f->blocks[in->a].parameter_count)
        return {.function = f, .fields = vir::operand_fields(in)};
    return vir::operand_iterator_lists(f, in, blocks);
}
/* past this a volatile copy is a volatile memcpy, not loads and stores of words: clang's limit
   on arm64 for a copy it does not call (16 stores of 16 bytes; 128 bytes on x86-64) */
inline constexpr uint64_t VOLATILE_COPY_BYTES = 256;

/* whether in is a volatile access (a memcpy's bit is its own: its flags have the source's
   alignment where the others' is) */
inline bool is_volatile(const vir::Insn &in)
{
    if (in.op == vir::Op::Memcpy)
        return in.flags & vir::VirInsnFlagCopyVolatile;
    return in.flags & vir::VirInsnFlagVol;
}

/* the next word (a value index or a block id) to read or rewrite; NULL at the end */
inline uint32_t *operand_iterator_next(vir::OperandIterator *it)
{
    if (it->field_mask) {
        it->pos = static_cast<uint32_t>(std::countr_zero(it->field_mask));
        it->field_mask &= it->field_mask - 1;
        return it->fields + it->pos;
    }
    if (!it->count)
        return nullptr;
    it->pos = 3;
    it->count--;
    uint32_t *word = &it->function->extra[it->base];
    it->base += it->stride;
    return word;
}

/* fn(word, pos) for each value operand of in, pos as OperandIterator::pos, in the iterator's order: the same walk without its state,
   for what reads every instruction of a function */
template <typename Fn>
inline void value_operands_each(vir::Function *f, vir::Insn *in, Fn &&fn)
{
    const uint8_t mask = vir::operand_field_masks[std::to_underlying(in->op)];

    if (mask & vir::OperandFieldsOnly) {
        if (mask & 1u)
            fn(in->a, 0u);
        if (mask & 2u)
            fn(in->b, 1u);
        if (mask & 4u)
            fn(in->c, 2u);
        return;
    }
    /* (one block in two ends in a br, most of them without arguments) */
    if (in->op == vir::Op::Br && in->a < f->block_count) {
        const uint32_t count = f->blocks[in->a].parameter_count;
        if (static_cast<uint64_t>(in->c) + count <= f->extra_count)
            for (uint32_t i = 0; i < count; i++)
                fn(f->extra[in->c + i], 3u);
        return;
    }
    const vir::OperandIterator it = vir::operand_iterator_lists(f, in, false);
    for (uint32_t k = 0; k < 3; k++)
        if (it.field_mask >> k & 1u)
            fn(it.fields[k], k);
    for (uint32_t i = 0, at = it.base; i < it.count; i++, at += it.stride)
        fn(it.function->extra[at], 3u);
}

/* whether `in` may have an operand among the `count` values from `first` on: a test of its three words, whatever they
   hold, for what looks for a few values' readers in all of a function.  One that has a list of operands always may */
inline bool may_read_range(const vir::Insn &in, uint32_t first, uint32_t count)
{
    if (in.a - first < count || in.b - first < count || in.c - first < count)
        return true;
    return in.op >= vir::Op::TargetFirst ||
           !(vir::operand_field_masks[std::to_underlying(in.op)] &
             vir::OperandFieldsOnly);
}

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
    uint32_t version{};
    vir::Target target{};
    common::vector<vir::UnitSymbol> symbols;
    common::vector<vir::UnitSignature> signatures;
    common::vector<uint32_t> signature_words;
    common::vector<vir::UnitAsm> asms;
    common::vector<vir::Item> item;
    common::vector<vir::Function>
        functions; /* saved copies; vir_function_load puts one into the thread's context */
    common::vector<uint32_t>
        function_symbols;            /* per function: its unit symbol */
    common::BlockArena<4096> memory; /* names and arrays of the unit */
};
void unit_init(vir::Unit *u);
void unit_free(vir::Unit *u);
/* only the functions with a nonzero byte in `kept` stay, in their order */
void unit_functions_keep(vir::Unit *u, const common::vector<uint8_t> &kept);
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
/* f as a unit of its own that virtest parses: the symbol references it uses become `extern`s (f's
   own its `func`) named by `name` (writes at most n bytes to buffer), its signatures `sig`s */
struct UnitNamer {
    void *context = nullptr;
    void (*symbol)(void *context, uint32_t reference, char *buffer,
                   size_t n) = nullptr;
    /* the asm template of id (strings that live while printing; arrays from Unit::memory) */
    void (*asm_template)(void *context, uint32_t id, vir::Unit *u,
                         vir::UnitAsm *out) = nullptr;
    /* a `; constants NAME...` line in front of the unit names the references this accepts, objects whose
       data never change and which the unit does not hold (null: no line) */
    bool (*is_constant)(void *context, uint32_t reference) = nullptr;
};
void print_function_unit(common::Buffer *b, vir::Target target,
                         const vir::Function *f, const vir::UnitNamer *name);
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

/* ---- binary form (11a): the unit appended to b; and read into u, which unit_init made: null, or what is
   wrong with the bytes (u is then only good for unit_free) ---- */
void unit_write(common::Buffer *b, const vir::Unit *u);
const char *unit_read(vir::Unit *u, const char *bytes, size_t n);

/* ---- verifier (12) ---- */
/* checks every rule of section 12; each failure is appended to out as
 * `@func bN.I: RULE: message` (the first max); returns the number of failures.
 * has_suspends: f is one that coroutine_split() is to be given (C8) */
uint32_t verify(vir::Function *f, const vir::Unit *u, common::Buffer *out,
                uint32_t max, bool has_suspends = false);
/* the rules of section 12 about instruction idx alone (T1-T6, M2, A1's signature): whether it
   keeps them; the first it breaks is appended to out (may be null) */
bool insn_check(vir::Function *f, uint32_t idx, common::Buffer *out);
const char *
function_name(const vir::Unit *u,
              const vir::Function *f); /* the name of f's symbol, or "?" */

/* The compare `a CODE b` (icmp's code, operands a and b) asks for the carry of p = add x, y or
 * the borrow of p = sub x, y: true exactly when it carried or borrowed (Carry::Set), or exactly
 * when it did not (Carry::Clear).  The carry of an addition is `p <u x`, `p <u y` and their
 * mirrors; the borrow of a subtraction is `x <u y`.  Used by the builder's carry placement and by
 * the lowerings that read such a compare from the flags of p. */
enum class Carry : uint8_t { None, Set, Clear };

inline vir::Carry carry_compare_kind(vir::Op op, uint32_t p, uint32_t x,
                                     uint32_t y, int code, uint32_t a,
                                     uint32_t b)
{
    bool straight = false, mirrored = false;

    if (op == vir::Op::Add) {
        straight = a == p && (b == x || b == y); /* p ? operand */
        mirrored = b == p && (a == x || a == y); /* operand ? p */
    } else if (op == vir::Op::Sub) {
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
