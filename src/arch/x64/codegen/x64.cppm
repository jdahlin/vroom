/*
 * vcc code generator, x86-64: the lowering of the walker's
 * operations (layer 2) to records (codegen/rec/record.h), the two-address pass
 * and the printer of clang's AT&T syntax.  System V ABI, Linux ELF; Windows x64.
 *
 * Registers are physical, numbered as the encoding does (rax 0 .. r15 15).
 * Temporaries come from the caller-saved rax rcx rdx rsi rdi r8 r9 r10;
 * r11 is the lowering's scratch and never handed out.  Operations that
 * need a fixed register (div: rax rdx, shifts: rcx) save what lives there
 * around themselves; a call saves the live temporaries.  Records are
 * three-address (r[0] = r[1] op r[2]) until twoaddr.c.  Frame slots are
 * rbp-relative.  Part of the codegen unity TU: every name starts with x64_
 * or X_.  Windows x64 and the Microsoft convention (PLAN-win64.md): abi-win64.c,
 * the frame in print.c.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include "common/attributes.h"

module codegen:x64;

import :internal;
import :walk;

extern "C++" {
namespace codegen
{

enum {
    Rax = 0,
    Rcx = 1,
    Rdx = 2,
    Rbx = 3,
    Rsp = 4,
    Rbp = 5,
    Rsi = 6,
    Rdi = 7,
    R8 = 8,
    R9 = 9,
    R10 = 10,
    R11 = 11,
    R12 = 12,
    R13 = 13,
    R14 = 14,
    R15 = 15,
    Xmm0 = 16,
    Xmm8 = 24,
    Xmm15 = 31,
    Rip = 32,
    X64RegisterFrame = 33,
    X64RegisterNone = 0xff
};
inline constexpr uint32_t X64_TEMPORARIES = 1u << Rax | 1u << Rcx | 1u << Rdx |
                                            1u << Rsi | 1u << Rdi | 1u << R8 |
                                            1u << R9 | 1u << R10;
/* floating point temporaries: xmm8-xmm14 (xmm0-7 carry arguments and results, xmm15 is scratch) */
/* xmm16-xmm31 (zmm16-zmm31): records 48-63.  Only VIR gives them out, to
 * 512-bit values, which only EVEX instructions touch.  No effects mask has
 * their bits (bit 63 is the flags'): a record writing one is never dead. */
inline constexpr auto X64_VECTOR_HIGH = 48;
constexpr bool x64_register_is_high_vector(int r)
{
    return r >= X64_VECTOR_HIGH && r < X64_VECTOR_HIGH + 16;
}
constexpr bool x64_register_is_xmm(int r)
{
    return (r >= Xmm0 && r <= Xmm15) || x64_register_is_high_vector(r);
}

/* the n of xmm n (ymm n, zmm n) */
inline int x64_vector_index(int r)
{
    if (x64_register_is_high_vector(r))
        return r - X64_VECTOR_HIGH + 16;
    return r - Xmm0;
}

enum {
    X64OpLabel, /* label */
    X64OpMov,   /* r0 = r1 (sz 4 or 8) */
    X64OpMovi,  /* r0 = imm */
    X64OpLd, /* r0 = [r1 + off (+ ref)]: sz bytes, cond 1 sign-extended (to 64 bits) */
    X64OpSt,       /* [r1 + off (+ ref)] = r2: sz bytes */
    X64OpLea,      /* r0 = r1 + off (+ ref) */
    X64OpLeascale, /* r0 = r1 + (r2 << sh), sz 4 zero-extends or sz 8 */
    /* r0 = r1 op r2 (sz 4 or 8) */
    X64OpAdd,
    X64OpSub,
    X64OpAnd,
    X64OpOr,
    X64OpXor,
    X64OpImul,
    X64OpAdc,
    X64OpSbb,
    /* r0 = r1 op imm (32-bit signed) */
    X64OpAddi,
    X64OpSubi,
    X64OpAndi,
    X64OpOri,
    X64OpXori,
    X64OpImuli,
    X64OpShli,
    X64OpShri,
    X64OpSari, /* r0 = r1 op imm */
    X64OpRoli, /* r0 = r1 rotated left by imm */
    X64OpShl,
    X64OpShr,
    X64OpSar, /* r0 = r1 op cl (r2 is rcx) */
    X64OpNeg,
    X64OpNot,   /* r0 = op r1 */
    X64OpCmp,   /* flags: r1 ? r2 */
    X64OpCmpi,  /* flags: r1 ? imm */
    X64OpBt,    /* flags: carry = r1's bit imm */
    X64OpTest,  /* flags: r1 & r1 */
    X64OpTestr, /* flags: r1 & r2 */
    X64OpTesti, /* flags: r1 & imm */
    X64OpSetcc, /* r0 = cond ? 1 : 0 (32 bits; X64SetccZeroed) */
    X64OpJmp,   /* label */
    X64OpJcc,   /* cond, label */
    X64OpCall,  /* ref; cond 1: variadic (al already set) */
    X64OpCallr, /* r1 */
    X64OpCallm, /* call the function whose address is at [r1 + (r3 << sh) + off (+ ref)]; r3 optional */
    X64OpTail, /* ref: terminal sibling-call marker, emitted after the epilogue */
    X64OpPush,
    X64OpPop,   /* r1 / r0 */
    X64OpAdjsp, /* rsp += imm */
    X64OpCqo,   /* rdx = sign of rax (sz 4: cltd, 8: cqto) */
    X64OpIdiv,
    X64OpDiv,   /* rdx:rax / r1: rax quotient, rdx remainder */
    X64OpMulw,  /* rdx:rax = rax * r1 (unsigned, 64 x 64 -> 128) */
    X64OpSmulw, /* rdx:rax = rax * r1 (signed, 64 x 64 -> 128) */
    X64OpUd2,
    X64OpTls, /* r0 = the address of ref, thread-local: cond 0 local-exec, 1 initial-exec;
			   2 general dynamic: rax = __tls_get_addr(ref's descriptor) (a call);
			   3 its offset from the thread pointer, from the GOT (the flags stay) */
    X64OpGot,  /* r0 = ref's address from the GOT */
    X64OpXchg, /* r0 <-> [r1 + off] (sz; locked) */
    X64OpXadd, /* lock xadd: r0 = [r1 + off], [r1 + off] += old r0 */
    X64OpCmpxchg, /* lock cmpxchg: if [r1 + off] == rax then = r2, else rax = [r1 + off] */
    X64OpMfence,
    X64OpBarrier, /* empty asm: a compiler memory/flags barrier, no machine instruction */
    X64OpJmpr,    /* jmp *r1 */
    X64OpJmpm,    /* jump to the address at [r1 + (r3 << sh) + off (+ ref)], as X64OpCallm */
    X64OpLeal,    /* r0 = the address of local label `label` */
    X64OpBlendvb, /* SSE4.1: xmm1 = select(xmm1, xmm2, high bits of xmm0) */
    X64OpPcmpstr, /* SSE4.2: xmm0/xmm1, eax/edx lengths; cond selects opcode, imm control */
    X64OpRaw,    /* inline asm: e->raw's text at off, ref bytes */
    X64OpNamed,  /* ref's name as a label here */
    X64OpEhmark, /* .Lvcceh<label>: a call site's bounds or a landing pad, for the exception table (no effect) */
    X64OpBsf,
    X64OpBsr, /* r0 = index of the lowest / highest set bit of r1 */
    X64OpTzcnt,
    X64OpLzcnt, /* the zeros below / above r1's one bits, all its bits for 0 (sz 4, 8; BMI, LZCNT) */
    X64OpBlsr,  /* r0 = r1 without its lowest one bit (sz 4, 8; BMI) */
    X64OpBlsi,  /* r0 = r1's lowest one bit alone (sz 4, 8; BMI) */
    X64OpBlsmsk, /* r0 = r1's lowest one bit and all below it (sz 4, 8; BMI) */
    X64OpAndn,   /* r0 = ~r1 & r2 (sz 4, 8; BMI) */
    X64OpBswap,  /* r0 = r0 byte-reversed (sz 4, 8) */
    X64OpCrc32, /* SSE4.2: r0 = crc32c(r1, low sz bytes of r2) (sz 1, 2, 4, 8; r0 32-bit unless sz 8) */
    X64OpPopcnt, /* r0 = number of one bits of r1 (sz 4, 8; POPCNT) */
    X64OpExt,    /* r0 = r1's low sz bytes extended to 64 bits (cond 1: sign) */
    X64OpRep, /* cond 0: rep movsb (rdi rsi rcx), 1: rep stosb (rdi al rcx) */
    /* SSE (X64_OP_LD/X64_OP_ST/X64_OP_MOV take xmm registers too) */
    X64OpFadd,
    X64OpFsub,
    X64OpFmul,
    X64OpFdiv,   /* r0 = r1 op r2 (sz 4 ss, 8 sd) */
    X64OpFxor,   /* r0 = r1 ^ r2 (xorps) */
    X64OpFequal, /* r0 = all ones where r1 == r2 (cond 1: !=, true of a NaN), else 0: cmpss, cmpsd */
    X64OpFsqrt,  /* scalar square root r0 = sqrt(r1) */
    X64OpFcmp, /* flags: ucomis (comis with a condition) r1 ? r2, without r2 the pooled constant `label` */
    X64OpFsetcc, /* r0 = (cond 0: ==, 1: !=) after X64_OP_FCMP/x87 compare, NaN-aware (r11 scratch) */
    X64OpCvti2f, /* xmm r0 = gpr r1: sz float size, sh int size (4, 8) */
    X64OpCvtf2i, /* gpr r0 = xmm r1 truncated: sz int size, sh float size */
    X64OpCvtf2f, /* xmm r0 = xmm r1: sz the result's size */
    X64OpX87,    /* cond: XF_* (with a memory operand where it takes one) */
    X64OpJte,    /* a jump table word: .long label - ref (both labels) */
    X64OpResumeFrame, /* rebuild realigned R12 from restored RBP after builtin longjmp */
    X64OpLdx,
    X64OpStx,   /* memory at r1 + (r3 << sh) + off; load r0 / store r2 */
    X64OpCmov,  /* r0 = flags[cond] ? r2 : r1 */
    X64OpTestm, /* flags: [r1 + (r3 << sh) + off] & (int32_t)ref; r3 optional */
    X64OpCmpm, /* compare memory r1+(r3<<sh)+off with r2 (X64_REGISTER_NONE: immediate ref); cond reverses operands */
    X64OpProbe, /* Windows: the stack pages rax bytes below rsp touched (callq ___chkstk_ms; it keeps every register) */
    X64OpFrameaddr, /* the Windows frame: r0 = rbp less its save area (print.c), the unwinder's establisher frame */
    X64OpTailcall, /* musttail: the epilogue, then jmp ref (cond 1: jmp *r1; cond 2: through memory, as
                     X64OpCallm); a register that the epilogue leaves alone */
    X64OpReturn, /* the epilogue and the return, in front of the cold blocks (else they are the end);
                   condition 1: the return alone, in front of the prologue */
    X64OpPrologue, /* the frame is made here, not at the entry (shrink-wrapping) */
    X64OpAlum, /* r0 = r2 op [r1 + off]: sz 4 or 8, op by cond: X64OpAdd, X64OpSub, X64OpAnd,
                  X64OpOr, X64OpXor or X64OpImul; a frame slot read as the operand (two-address:
                  a mov r0, r2 in front, then r2 is r0).  Also X64OpFadd to X64OpFdiv; r1 rip
                  without a ref: the pooled constant `label` */
    X64OpRmw, /* [r1 + (r3 << sh) + off] = [...] op r2 (X64_REGISTER_NONE: the immediate ref); op by
                 cond: X64OpAdd, X64OpSub, X64OpAnd, X64OpOr or X64OpXor; r3 optional; a read-modify-write of memory */
    X64OpSti, /* [r1 + off (+ ref)] = imm32 (sz 1, 2, 4, or 8 sign-extended): the immediate
                 in r2, r3, cond and shift (x64_store_immediate) */
    X64OpFld, /* r0 (an xmm register) = the function's pooled constant `label` (sz 4 or 8),
                 movss/movsd .LCPI<function>_<label>(%rip) */
    X64OpStxi, /* [r1 + (r3 << sh) + off] = a 24-bit signed immediate (x64_indexed_store_immediate) */
    X64OpCount
};

enum {
    X64X87Ldt,
    X64X87Stpt,
    X64X87Ld,
    X64X87Stp,
    X64X87Ild,
    X64X87Istp,
    X64X87Add,
    X64X87Sub,
    X64X87Mul,
    X64X87Div,
    X64X87Chs,
    X64X87Ucomip,
    X64X87Pop,
    X64X87Stcw,
    X64X87Ldcw,
    X64X87Ldz,
    X64X87Sqrt
};

/* condition codes in encoding order */
enum {
    X64ConditionO,
    X64ConditionNo,
    X64ConditionB,
    X64ConditionAe,
    X64ConditionE,
    X64ConditionNe,
    X64ConditionBe,
    X64ConditionA,
    X64ConditionS,
    X64ConditionNs,
    X64ConditionP,
    X64ConditionNp,
    X64ConditionL,
    X64ConditionGe,
    X64ConditionLe,
    X64ConditionG
};

/* x64_context_get allocates it zeroed; the initializers say the same */
struct X64LoweringContext {
    Record *records{}; /* the function's records */
    uint32_t record_count{}, record_capacity{};
    Record *two_address_records{}; /* twoaddr.c's output */
    uint32_t temporaries_in_use{}; /* temporaries in use (bit = register) */
    bool
        asm_callee_saved{}; /* inside an asm: out of temporaries, take a callee-saved register (saved by the prologue) */
    int outstanding_pushes{}; /* 8-byte pushes outstanding (the call alignment) */
    bool
        frame_free{}; /* frame.c: no frame/stack dependency in the final body */
    /* the function's floating-point constants, X64OpFld's pool (printed after it) */
    std::array<uint64_t, 64> float_pool{};
    uint32_t float_pool_count{};
    /* its vector constants (VIR's vconst), printed after it: 16, 32 or 64 bytes each */
    struct VectorConstant {
        std::array<uint32_t, 16> words;
        uint32_t bytes;
    };
    std::array<VectorConstant, 64> vector_pool{};
    uint32_t vector_pool_count{};
    bool
        red_zone{}; /* frame.cpp: the locals below rsp, which never moves (no subq, no movq %rbp, %rsp) */
    uint32_t return_label{}; /* the label of the epilogue */
    bool returns_in_body{};  /* it is at an X64OpReturn, not at the end */
    bool
        stack_pointer_frame{}; /* allocated VIR: virtual frame base, leaving rbp allocatable */
    int64_t frame_size{},
        stack_pointer_delta{}; /* printer's final frame and temporary outgoing arguments */
    /* the function's incoming arguments (abi.c) */
    int interrupt{}; /* interrupt handler parameter count, zero for normal ABI */
    int general_register_arguments{},
        float_register_arguments{}; /* named arguments in general and vector registers */
    int32_t stack_argument_bytes{}; /* bytes of named stack arguments */
    int64_t
        result_pointer_slot{}; /* frame slot of the hidden result pointer (0: none) */
    int64_t
        variadic_save_slot{}; /* variadic: the register save area's slot (0: none) */
    int64_t callee_save_slots
        [16]{}; /* callee saves for asm and register locals: prologue/epilogue + CFI */
    /* a frame from rsp: the callee-saved registers pushed in front of it, as many as there is room
       for in its first bytes (x64_pushes_reserve); others have a slot */
    uint32_t pushed_registers{}, push_room{};
    uint32_t result_registers{}; /* (bit = register) */
    /* PLAN-win64.md: the function's convention is Microsoft's (msfn); its frame is the Windows
	   one (winframe: Windows, or an ms_abi function: print.c saves the callee-saved registers
	   the body writes, below rbp, and Windows gets the .seh_* directives); csmask: registers
	   asm and register locals take (x64_callee_save_use); wsave: the bytes of that save area, which the
	   printer puts between rbp and the locals */
    bool msfn{}, winframe{};
    /* preserve_most and preserve_all (ast_preserve): the vector registers
       the prologue saves, their frame slots (0: not saved) and width */
    int64_t vector_save_slots[16]{};
    uint32_t vector_save_bytes{};
    uint64_t csmask{};
    /* the function is preserve_none: a jump out of it passes r12 to r15 */
    bool preserves_none{};
    /* the callee-saved registers the allocator gave to values: x64_finish saves those that a
       record still writes (a value folded into its reader's operand has no register) */
    uint64_t allocated_callee_saved{};
    int64_t wsave{};
};

/* in an X64_OP_RAW text: the next number is a local's frame displacement, which print.c moves below the
   Windows frame's save area */
inline constexpr char X_ASMFRAME = '\001';

/* the integer argument registers, in order */
inline int x64_argument_register(int i)
{
    static constexpr uint8_t r[6] = {Rdi, Rsi, Rdx, Rcx, R8, R9};
    return r[i];
}
/* ... of preserve_none, as LLVM's CC_X86_64_Preserve_None: r12 to r15 first, which the callee of a slow path keeps.
   (Then r11 and rax, which a call here needs for itself: a function with that many is refused.)
   An integer of 8 or 16 bits is in the first of the C convention's, place 4 on, that is left. */
inline constexpr std::array<uint8_t, 10> X64_PRESERVE_NONE_ARGUMENTS = {
    R12, R13, R14, R15, Rdi, Rsi, Rdx, Rcx, R8, R9};
/* the registers that a preserve_none callee writes and one of the C convention keeps */
inline constexpr uint32_t X64_PRESERVE_NONE_WRITTEN =
    1u << Rbx | 1u << R12 | 1u << R13 | 1u << R14 | 1u << R15;
/* X64OpCall's and X64OpCallr's shift: the callee's convention */
enum { X64CalleeStandard, X64CalleeMicrosoft, X64CalleePreserveNone };
X64LoweringContext *x64_context_get(CodegenContext *e);
void x64_pushes_reserve(CodegenContext *e, uint64_t saved);
Record *x64_record_emit_three_registers(CodegenContext *e, int op, int sz,
                                              int r0, int r1, int r2);
void x64_record_emit_memory(CodegenContext *e, int op, int sz, int r,
                                  const CodegenLvalue *l, bool sgn);
void x64_mov(CodegenContext *e, int rd, int rs);
void x64_record_emit_move_immediate(CodegenContext *e, int r, int64_t v);
uint64_t x64_registers_written(CodegenContext *e);
void x64_callee_save_use(
    CodegenContext *e,
    int r); /* a callee-saved register used: the prologue saves it */
int x64_asm_register_find(
    const char
        *s); /* asm.c: a register name (with or without %), -1 for none */
Record *x64_record_emit(CodegenContext *e, int op);
void x64_two_address_convert(CodegenContext *e);

uint32_t x64_tail_ref(const CodegenContext *e);
bool x64_framefree_candidate(CodegenContext *e);
bool x64_framefree_record(CodegenContext *e, const Record *i);
bool x64_copy_forward_at(CodegenContext *e, uint32_t k);
bool x64_last_u32(const CodegenContext *e, int r);
void x64_dead(CodegenContext *e);
void x64_zero_idioms(CodegenContext *e);
void x64_loops_align(CodegenContext *e);
/* the record is x64_loop_alignment: text, but no instruction */
bool x64_record_is_loop_alignment(const CodegenContext *e,
                                        const Record *i);
void
x64_dead_budget(CodegenContext *e,
                uint32_t budget); /* internal bounded-fallback contracts */
/* effects.c: logical records before or after two-address expansion. */
const uint8_t *x64_flow_table();
/* Prepared for shared copy/liveness passes; also exercised by contract tests. */
VUNUSED RecordEffects x64_record_effects(const CodegenContext *e,
                                               const Record *i);
void x64_function_print(CodegenContext *e, common::Buffer *b, uint32_t s);
/* an X64OpSetcc's shift field: its register is zero already, so nothing extends the byte
   (x64_two_address_convert) */
inline constexpr int X64SetccZeroed = 1;
/* a raw record's shift field: its text is the user's inline asm */
inline constexpr int X64RawUser = 1;
/* a loop's head at 16 bytes, as clang: where a short loop falls across fetch lines decides its speed */
inline constexpr char x64_loop_alignment[] =
    "\t.p2align\t4\n"; // NOLINT(modernize-avoid-c-arrays): text
void x64_vex_rewrite(common::Buffer *b, size_t from);
bool x64_vex_three_operands(const char *text);
/* fp.c: long double loaded to st(0), st(0) stored and popped */

void x64_label_name_append(common::Buffer *b, uint32_t s, uint32_t l);
void x64_register_name_append(common::Buffer *b, int r, int sz);
/* the instruction of an opcode from X64OpBsf to X64OpBlsmsk and of X64OpPopcnt: one register to
   another */
const char *x64_bits_mnemonic(int opcode);
int x64_memory_base_register(CodegenContext *e, const CodegenLvalue *l,
                                   uint32_t *ref);
bool x64_target_has_no_simd(CodegenContext *e);
bool x64_target_has_feature(CodegenContext *e, unsigned feature);
bool x64_target_has_no_x87(CodegenContext *e);
/* VIR's x86 operation (Op::X86): the code naming an instruction */
enum {
    X64X86Table = 1 << 12,     /* bits 0-11: a row of the builtin table */
    X64X86Immediate = 1 << 13, /* bits 16-23: the immediate */
    X64X86Unary = 1 << 14,
    X64X86Shift = 1 << 15 /* op $count, d */
};
const char *x64_x86_code_mnemonic(uint32_t code);
/* how a 16-byte integer vector operation is done in SSE2 (the direct emitter's
   plan): the instruction's code, the operands swapped, the result inverted,
   both signs flipped first (unsigned order), a 32-bit multiply (no pmulld) */
struct X64VectorPlan {
    uint32_t code;
    bool swap, invert, bias, dwords;
};
bool x64_vector_plan_get(CodegenContext *e, int op,
                               cc::AstQualifiedType vt, bool a_vector,
                               bool b_vector, bool unary, X64VectorPlan *out);
bool x64_x86_operation_code(CodegenContext *e, int op,
                                  cc::AstQualifiedType vt, uint32_t *code,
                                  bool *swapped);
bool x64_x86_shift_code(CodegenContext *e, int op,
                              cc::AstQualifiedType vt, int64_t count,
                              uint32_t *code);
bool x64_x86_shuffle_code(CodegenContext *e, const int *bytes,
                                X64X86Shuffle *out);
bool x64_x86_code_exists_on_zmm(uint32_t code);
const char *x64_prefetch_name(int kind); /* (WALK_LOWER(prefetch)) */
/* node n of C's tree, a builtin, as a call; its table None: no x86 one */
X86BuiltinCall x64_x86_call(CodegenContext *e, uint32_t n);
/* what a call is in a function with these features, each a false when it is something else
   (x64_operator_of() asks them all):
   an instruction on whole registers, */
bool x64_float_code(const X86BuiltinCall &call, X86Features features,
                    X86Operator *out);
/* ... on each 128-bit part alone (count: by a shift count), */
bool x64_halved_code(const X86BuiltinCall &call, X86Features features,
                     uint32_t *code, bool *count);
bool x64_gather_code(const X86BuiltinCall &call, X86Features features,
                     X86Operator *out);
bool x64_load_code(const X86BuiltinCall &call, X86Features features);
bool x64_mask_memory_code(const X86BuiltinCall &call, X86Features features,
                          X86Operator *out);
/* ... between two widths of vector, */
bool x64_mixed_code(const X86BuiltinCall &call, X86Features features,
                    X86Operator *out);
/* ... of the instruction table, from vectors (and a constant; held: X86BuiltinCall::Argument::is_held
   is one too) */
bool x64_table_code(const X86BuiltinCall &call, X86Features features,
                    bool held, uint32_t *code, unsigned *operands);
/* an AVX2 builtin that crosses the halves: 1 movmskps256, 2 permvarsi256,
   12 permvarsf256, 0 otherwise */
int x64_crossing_code(const X86BuiltinCall &call, X86Features features);
bool x64_x86_operator_code(const char *mnemonic, uint32_t *code);
/* an X64OpLd's shift (otherwise unused): its register is read once, by the record that
   reads it next, and not after (set by the VIR lowering) */
inline constexpr uint8_t X64LoadDiesAtReader = 1;
/* ... and that of a spilled value's reload: its register may be read again, so that it is folded
   only where the records show it written first */
inline constexpr uint8_t X64LoadReloads = 2;
/* X64_OP_LD.sh: such a reload that dies at its one reader */
inline constexpr uint8_t X64LoadReloadDies = 3;
/* the same mark on an indexed load (X64OpLdx), in its unused second register field */
inline constexpr uint8_t X64IndexedLoadDiesAtReader = 0xfe;
/* ... and once its reader reads the memory itself: the record stays, printed as nothing */
inline constexpr uint8_t X64IndexedLoadFolded = 0xfd;
/* an indexed load whose reader reads the memory itself (it stays in the records, emitting
   nothing: the passes that scan them take it for gone) */
inline bool x64_indexed_load_is_folded(const Record *r)
{
    return r->opcode == X64OpLdx && r->registers[2] == X64IndexedLoadFolded;
}

/* an X64OpExt's unused second register field: its register is read once, by the record that reads it next */
inline constexpr uint8_t X64ExtensionDiesAtReader = 0xfe;

/* zero extension k, whose only reader tests it for zero: the test reads the narrow register itself (copies.cpp) */
bool x64_extension_test_fold_at(CodegenContext *e, uint32_t k);
/* load k folded into its only reader, as X64OpAlum or X64OpCmpm (copies.cpp) */
bool x64_load_operand_fold_at(CodegenContext *e, uint32_t k);
/* load k folded into the call or the tail call through what it loads */
bool x64_load_call_fold_at(CodegenContext *e, uint32_t k);
/* bits' index in the function's constant pool, added if new; the pool's size when full */
inline uint32_t x64_float_pool_index(X64LoweringContext *x, int64_t bits)
{
    auto u = static_cast<uint64_t>(bits);
    for (uint32_t k = 0; k < x->float_pool_count; k++)
        if (x->float_pool[k] == u)
            return k;
    if (x->float_pool_count == x->float_pool.size())
        return x->float_pool_count;
    x->float_pool[x->float_pool_count] = u;
    return x->float_pool_count++;
}
/* the locals of `frame` bytes fit System V's red zone and nothing moves rsp (frame.cpp) */
bool x64_frame_in_red_zone(CodegenContext *e, int64_t frame);
bool x64_vector_shuffle_exists(CodegenContext *e, const int *bytes);
const char *x64_x86_stencil_name(unsigned row);
/* a stencil's name without __builtin_; "": the call is none */
const char *x64_stencil_name(const X86BuiltinCall &call);
/* the text of a stencil(): its number and constants are X86StencilCode's */
void x64_x86_stencil_append(common::Buffer *rb, uint32_t number, uint32_t key);
/* the number of the code that stores the x87 control word at the block's start */
uint32_t x64_rounding_mode_code();
bool x64_vector_operation_exists(CodegenContext *e, int op,
                                       cc::AstQualifiedType vt, bool a_vector,
                                       bool b_vector, bool unary);
void x64_nofp(CodegenContext *e);
void x64_x87(CodegenContext *e, int xf, const CodegenLvalue *l, int sz);
/* an x87 record (fp.c) */ /* fatal under -mgeneral-regs-only / -mno-sse */
/* abi-win64.c: the Microsoft x64 convention */
int x64w_argreg(int i);

/* eh.cpp: C++ exceptions' landing pads and table */
uint32_t x64_eh_call_site_new(WalkState *state);
bool x64_eh_wanted(CodegenContext *e);
void x64_lsda_append(CodegenContext *e, common::Buffer *b, uint32_t s);

/* the registers' names by size (print.cpp and the VIR lowering print them) */
inline constexpr const char *const x64_register_names_64[] = {
    "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", "r8",
    "r9",  "r10", "r11", "r12", "r13", "r14", "r15", "rip"};
inline constexpr const char *const x64_register_names_32[] = {
    "eax", "ecx", "edx",  "ebx",  "esp",  "ebp",  "esi",  "edi",
    "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"};
inline constexpr const char *const x64_register_names_16[] = {
    "ax",  "cx",  "dx",   "bx",   "sp",   "bp",   "si",   "di",
    "r8w", "r9w", "r10w", "r11w", "r12w", "r13w", "r14w", "r15w"};
inline constexpr const char *const x64_register_names_8[] = {
    "al",  "cl",  "dl",   "bl",   "spl",  "bpl",  "sil",  "dil",
    "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b"};

/*
 * An operand: in a register (a temporary, or a fixed one a constraint or
 * a register variable names), in memory (an lvalue, or a slot holding an
 * input's value), or an immediate.  Fixed registers and clobbers are
 * reserved before any operand is evaluated: a temporary that is live in
 * one (the enclosing expression's) is saved to a slot and restored after.
 */
enum {
    X64AsmOperandRegister,
    X64AsmOperandMemory,
    X64AsmOperandImmediate,
    X64AsmOperandX87
}; /* X64_ASM_OPERAND_X87: on the x87 stack, reg 0 st(0) (t), 1 st(1) (u) */

struct X64AsmOperand {
    uint8_t kind, register_number, is_output, is_input_output, is_float, fixed;
    int8_t
        tied_output; /* an input: the output it shares a register with, -1 none */
    int size;        /* the operand's size in bytes (register names) */
    CodegenValue
        value; /* X64_ASM_OPERAND_IMMEDIATE: the value; an input's value until it is placed */
    CodegenLvalue
        lvalue; /* X64_ASM_OPERAND_MEMORY: the memory; outputs: where the result goes */
    cc::AstQualifiedType type;
    uint32_t name;
};

/* asm statement a's template with operands op (nplus "+" outputs) into rb: labels[k]
   is label k's, serial the statement's number (%=) */
void x64_asm_template_append(CodegenContext *e, common::Buffer *rb,
                                   const AstAsmStatement *a, uint32_t loc,
                                   const X64AsmOperand *op, uint32_t nplus,
                                   const uint32_t *labels, uint32_t serial);
/* does constant v fit x86 immediate constraint letter ch */
bool x64_asm_immediate_check(int ch, I128 v);
/* the register a clobber or register variable names, -1 none */
int x64_asm_register_lookup(const char *s);
/* a flag output's value in register r: set<condition>, then zero-extended */
void x64_asm_flag_output_append(common::Buffer *rb, const char *condition,
                                      int r);
/* the lowering functions of x86-64 that VIR's lowering (arch/x64/vir/) calls */
CodegenLvalue x64_fr(int64_t off); /* frame slot off */
int x64_treg(CodegenContext *e);   /* a free temporary */
                                   /* rd = rs (64 bits) */
    void
    x64_debugtrap(
        CodegenContext *e,
        uint32_t
            immediate); /* __builtin_debugtrap, __builtin_arm_trap: execution may resume */
void x64_dbgrow(CodegenContext *e,
                      uint32_t loc); /* -g: line row at the next instruction */
void x64_label(CodegenContext *e, uint32_t l);
void x64_jump(CodegenContext *e, uint32_t l);
void x64_named(
    CodegenContext *e,
    uint32_t
        ref); /* a label with a symbol name here (ref: CODEGEN_REFERENCE_LABEL, an address taken) */
void x64_begin(CodegenContext *e, uint32_t s);
void x64_finish(CodegenContext *e, uint32_t s, uint32_t result);

/* X64OpSti's 32-bit immediate, kept in the bytes a store's memory operand leaves free */
inline void x64_store_immediate_set(Record *r, int32_t v)
{
    auto u = static_cast<uint32_t>(v);
    r->registers[2] = static_cast<uint8_t>(u);
    r->registers[3] = static_cast<uint8_t>(u >> 8);
    r->condition = static_cast<uint8_t>(u >> 16);
    r->shift = static_cast<uint8_t>(u >> 24);
}
/* X64OpStxi's immediate, in the bytes an indexed store with no value register leaves free: r2, r0 and the
   condition (24 bits, signed) */
inline constexpr int64_t X64_INDEXED_IMMEDIATE_MAX = (1 << 23) - 1;
inline void x64_indexed_store_immediate_set(Record *r, int64_t v)
{
    auto u = static_cast<uint32_t>(v);
    r->registers[2] = static_cast<uint8_t>(u);
    r->registers[0] = static_cast<uint8_t>(u >> 8);
    r->condition = static_cast<uint8_t>(u >> 16);
}
inline int64_t x64_indexed_store_immediate(const Record *r)
{
    uint32_t u = r->registers[2] | static_cast<uint32_t>(r->registers[0]) << 8 |
                 static_cast<uint32_t>(r->condition) << 16;
    if (u & 0x800000)
        u |= 0xff000000;
    return static_cast<int32_t>(u);
}
/* The immediate of X64OpTestm, X64OpCmpm and X64OpRmw: in `reference`; next to a symbol
   (sym(%rip)), which is there, a signed byte in `shift`, as such an operand has no index */
constexpr bool x64_memory_immediate_fits(bool symbol, int64_t v)
{
    return !symbol || v == static_cast<int8_t>(v);
}
/* (an instruction with an immediate has that in `reference`) */
constexpr bool x64_record_is_thread_load(const Record &r)
{
    return r.opcode == X64OpLd && r.registers[1] != Rip &&
           reference_kind(r.reference) == CodegenReferenceThread;
}
inline void x64_memory_immediate_set(Record *r, int32_t v)
{
    if (r->registers[1] == Rip)
        r->shift = static_cast<uint8_t>(v);
    else
        r->reference = static_cast<uint32_t>(v);
}
inline uint32_t x64_memory_immediate(const Record *r)
{
    if (r->registers[1] == Rip)
        return static_cast<uint32_t>(int32_t{static_cast<int8_t>(r->shift)});
    return r->reference;
}
inline int32_t x64_store_immediate(const Record *r)
{
    uint32_t u = r->registers[2] | static_cast<uint32_t>(r->registers[3]) << 8 |
                 static_cast<uint32_t>(r->condition) << 16 |
                 static_cast<uint32_t>(r->shift) << 24;
    return static_cast<int32_t>(u);
}

} // namespace codegen

} // extern "C++"
