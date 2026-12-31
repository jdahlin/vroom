/* x86-64 lowering of VIR: constants, memory operands and the folds into one instruction. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module codegen;

import :internal;
import :x64_lowering;

extern "C++" {

namespace codegen
{

bool x64_vir_value_immediate(const vir::Function *f, uint32_t v, int64_t *value)
{
    const vir::Insn *i = &f->insns[v];
    if (i->op != vir::Op::Iconst)
        return false;
    int64_t k = 0;
    if (i->type == vir::Type::I32) {
        k = static_cast<int64_t>(static_cast<int32_t>(i->b));
    } else {
        k = x64_vir_constant_bits(i);
    }
    if (k != static_cast<int32_t>(k))
        return false;
    *value = k;
    return true;
}

bool x64_vir_memory_block_is_small(const vir::Function *f, const vir::Insn *i)
{
    const vir::Insn *count = &f->insns[i->c];
    /* (a block's flags are alignments: the source's bit 8 is a load's volatile
       bit) */
    if (count->op != vir::Op::Iconst)
        return false;
    auto n = static_cast<uint64_t>(x64_vir_constant_bits(count));
    if (i->op == vir::Op::Memcpy)
        return n <= 128;
    const vir::Insn *byte = &f->insns[i->b];
    return n <= 256 && byte->op == vir::Op::Iconst && !(byte->b & 255);
}

bool x64_vir_value_is_supported(const vir::Function *f, uint32_t v)
{
    const vir::Insn *i = &f->insns[v];
    bool vec = vir::type_is_vector(i->type);
    switch (i->op) {
    case vir::Op::Bswap:
    case vir::Op::Clz:
    case vir::Op::Ctz:
    case vir::Op::Crc32c64:
    case vir::Op::X86:
    case vir::Op::X86Gather:
    case vir::Op::X86GatherMask:
    case vir::Op::X86MaskLoad:
    case vir::Op::X86MaskStore:
    case vir::Op::X87:
        return true;
    case vir::Op::Acas:
    case vir::Op::Axadd:
    case vir::Op::
        Axchg: /* (narrower: the instruction at its width, then an extension) */
        return (1 << vir::insn_width_log2(i->flags)) <=
               x64_vir_type_size(i->type);
    case vir::Op::Popcnt:
        return true; /* (the target's POPCNT: x64_vir_function_lower checks it) */
    case vir::Op::Proj:
    case vir::Op::Nop:
    case vir::Op::Bparam:
    case vir::Op::Param:
    case vir::Op::Load:
    case vir::Op::Store:
    case vir::Op::Br:
    case vir::Op::Brif:
    case vir::Op::Ret:
    case vir::Op::Trap:
    case vir::Op::Debugtrap:
    case vir::Op::Alloca:
    case vir::Op::Stacksave:
    case vir::Op::Stackrestore:
    case vir::Op::Frameaddr:
    case vir::Op::Retaddr:
    case vir::Op::Setjmp:
    case vir::Op::Longjmp:
    case vir::Op::Barrier:
    case vir::Op::Asm:
    case vir::Op::Asmgoto:
    case vir::Op::Prefetch:
    case vir::Op::VaStart:
    case vir::Op::Call:
    case vir::Op::Invoke:
    case vir::Op::Landingpad:
    case vir::Op::Ehtypeid:
    case vir::Op::Resume:
    case vir::Op::Memcpy:
    case vir::Op::Memset:
    case vir::Op::Ibr:
    case vir::Op::Switch:
    case vir::Op::Aload:
    case vir::Op::Astore:
    case vir::Op::Afence:
    case vir::Op::Ptradd:
    case vir::Op::Psub:
    case vir::Op::P2i:
    case vir::Op::I2p:
    case vir::Op::Ext:
    case vir::Op::Trunc:
    case vir::Op::Icmp:
    case vir::Op::Fcmp:
    case vir::Op::Select:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Rotl:
    case vir::Op::Bitcast:
    case vir::Op::S2f:
    case vir::Op::F2s:
    case vir::Op::Vfcmp:
    case vir::Op::Vbitsel:
    case vir::Op::X86Dot:
    case vir::Op::Vs2f:
    case vir::Op::Vf2s:
    case vir::Op::Vwiden:
    case vir::Op::Vnarrow:
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt:
    case vir::Op::Fma: /* (made where the target has FMA) */
    case vir::Op::Neg:
    case vir::Op::Not:
        return true;
    case vir::Op::Ashr: /* (psraq is AVX-512's: the vectorizer does without) */
        return i->type != vir::Type::I64x2;
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
    case vir::Op::Srem:
    case vir::Op::Urem:
    case vir::Op::Smulhi:
    case vir::Op::Umulhi:
    case vir::Op::Umulwide:
    case vir::Op::Addc:
    case vir::Op::Subb:
    case vir::Op::Carry:
        return true;
    case vir::Op::U2f:
        return f->insns[i->a].type == vir::Type::I32 ||
               i->type == vir::Type::F64;
    case vir::Op::F2u:
        return i->type == vir::Type::I32;
    case vir::Op::Vicmp:
        return (i->type == vir::Type::I32x4 || i->type == vir::Type::I16x8 ||
                i->type == vir::Type::I64x2) &&
               (i->flags & 15) < 10;
    case vir::Op::Mul:
        return !vec || i->type == vir::Type::I32x4 ||
               i->type == vir::Type::I16x8;
    case vir::Op::Fext:
    case vir::Op::Ftrunc:
        return true;
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
    case vir::Op::Fmin:
    case vir::Op::Fmax:
        return true;
    case vir::Op::Vinsert:
    case vir::Op::Vextract:
    case vir::Op::Vjoin:
    case vir::Op::Vhalf:
    case vir::Op::Vshuffle:
    case vir::Op::Vconst:
    case vir::Op::Vsplat:
    case vir::Op::Vseries:
    case vir::Op::Vrev:
    case vir::Op::Vreduce:
        return true;
    default:
        return false;
    }
}

/* the instruction of an operation on two scalar floats, whose second operand may be in memory;
   nullptr: in is no such operation */
const char *x64_vir_scalar_mnemonic(const vir::Insn &in)
{
    struct Row {
        vir::Op op;
        const char *single, *twice;
    };
    static constexpr auto rows = std::to_array<Row>({
        {.op = vir::Op::Fadd, .single = "addss", .twice = "addsd"},
        {.op = vir::Op::Fsub, .single = "subss", .twice = "subsd"},
        {.op = vir::Op::Fmul, .single = "mulss", .twice = "mulsd"},
        {.op = vir::Op::Fdiv, .single = "divss", .twice = "divsd"},
        {.op = vir::Op::Fmin, .single = "minss", .twice = "minsd"},
        {.op = vir::Op::Fmax, .single = "maxss", .twice = "maxsd"},
    });
    for (const Row &row : rows) {
        if (row.op != in.op)
            continue;
        if (in.type == vir::Type::F64)
            return row.twice;
        return row.single;
    }
    return nullptr;
}

/* Edits are sorted by instruction. A folded index must survive the intervening
 * reloads/rematerializations; memory consumers require no intervening edit. */
bool x64_vir_fold_edits_check(X64VirContext *context, uint32_t b, uint32_t pos,
                              int keep)
{
    uint32_t lo = context->allocation
                      ->block_offsets[context->function->block_count + 1 + b],
             hi = context->allocation
                      ->block_offsets[context->function->block_count + 2 + b],
             end = hi;
    while (lo < hi) {
        uint32_t m = lo + (hi - lo) / 2;
        if (context->allocation->edit[m].pos < pos)
            lo = m + 1;
        else
            hi = m;
    }
    for (uint32_t k = lo; k < end && context->allocation->edit[k].pos == pos;
         k++) {
        const vir::Edit *edit = &context->allocation->edit[k];
        if (edit->kind == vir::VirEditSwap)
            continue; /* (writes no register) */
        if (keep == X64RegisterNone ||
            (edit->kind != vir::VirEditRematerialize &&
             edit->kind != vir::VirEditReload) ||
            x64_vir_register_number(edit->dst) == keep)
            return false;
    }
    return true;
}

/* The edits before instruction pos leave registers base and index alone: reloads and
 * rematerializations into other registers (a store's constant or spilled value) cannot change
 * an address that the consumer at pos reads from them. */
static bool x64_vir_edits_spare(X64VirContext *context, uint32_t b,
                                uint32_t pos, int base, int index)
{
    uint32_t lo = context->allocation
                      ->block_offsets[context->function->block_count + 1 + b],
             hi = context->allocation
                      ->block_offsets[context->function->block_count + 2 + b],
             end = hi;
    while (lo < hi) {
        uint32_t m = lo + (hi - lo) / 2;
        if (context->allocation->edit[m].pos < pos)
            lo = m + 1;
        else
            hi = m;
    }
    for (uint32_t k = lo; k < end && context->allocation->edit[k].pos == pos;
         k++) {
        const vir::Edit *edit = &context->allocation->edit[k];
        if (edit->kind == vir::VirEditSwap)
            continue;
        int dst = x64_vir_register_number(edit->dst);

        if ((edit->kind != vir::VirEditRematerialize &&
             edit->kind != vir::VirEditReload) ||
            dst == base || dst == index)
            return false;
    }
    return true;
}

bool x64_vir_vector_commutes(const char *mnemonic)
{
    static const auto commutative = std::to_array<const char *const>(
        {"paddb",   "paddw",   "paddd",   "paddq",   "pand",    "por",
         "pxor",    "pmullw",  "pminsw",  "pmaxsw",  "pmulhw",  "pmulhuw",
         "pmaddwd", "addps",   "addpd",   "mulps",   "mulpd",   "pmulld",
         "pminsd",  "pmaxsd",  "pminud",  "pmaxud",  "pminub",  "pmaxub",
         "pminuw",  "pmaxuw",  "pminsb",  "pmaxsb",  "pmuludq", "pmuldq",
         "pavgb",   "pavgw",   "psadbw",  "paddsb",  "paddsw",  "paddusb",
         "paddusw", "pcmpeqb", "pcmpeqw", "pcmpeqd", "pcmpeqq", "pmulhrsw",
         "andps",   "andpd",   "orps",    "orpd",    "xorps",   "xorpd"});

    for (const char *name : commutative)
        if (!strcmp(mnemonic, name))
            return true;
    return false;
}

/* the EVEX form of mnemonic reads one element of lane bytes and copies it to every lane
   ({1to16}, {1to8}).  The bitwise ones are the quadword ones (x64_vir_x86_wide_emit) */
static bool x64_vir_vector_broadcasts(const char *mnemonic, uint32_t lane)
{
    static const auto dwords = std::to_array<const char *const>(
        {"addps", "subps", "mulps", "divps", "minps", "maxps", "paddd", "psubd",
         "pmulld", "pminsd", "pmaxsd", "pminud", "pmaxud"});
    static const auto quadwords = std::to_array<const char *const>(
        {"addpd", "subpd", "mulpd", "divpd", "minpd", "maxpd", "paddq", "psubq",
         "pand", "por", "pxor"});
    bool found = false;

    if (lane == 4)
        for (const char *name : dwords)
            found = found || !strcmp(mnemonic, name);
    if (lane == 8)
        for (const char *name : quadwords)
            found = found || !strcmp(mnemonic, name);
    return found;
}

const char *x64_vir_vector_mnemonic(const vir::Insn &in)
{
    struct Row {
        vir::Op op;
        const char *words, *dwords, *qwords, *floats, *doubles;
    };
    static constexpr auto rows = std::to_array<Row>({
        {.op = vir::Op::Add,
         .words = "paddw",
         .dwords = "paddd",
         .qwords = "paddq",
         .floats = "",
         .doubles = ""},
        {.op = vir::Op::Sub,
         .words = "psubw",
         .dwords = "psubd",
         .qwords = "psubq",
         .floats = "",
         .doubles = ""},
        {.op = vir::Op::Mul,
         .words = "pmullw",
         .dwords = "",
         .qwords = "",
         .floats = "",
         .doubles = ""},
        {.op = vir::Op::Umulhi,
         .words = "pmulhuw",
         .dwords = "",
         .qwords = "",
         .floats = "",
         .doubles = ""},
        {.op = vir::Op::And,
         .words = "pand",
         .dwords = "pand",
         .qwords = "pand",
         .floats = "",
         .doubles = ""},
        {.op = vir::Op::Or,
         .words = "por",
         .dwords = "por",
         .qwords = "por",
         .floats = "",
         .doubles = ""},
        {.op = vir::Op::Xor,
         .words = "pxor",
         .dwords = "pxor",
         .qwords = "pxor",
         .floats = "",
         .doubles = ""},
        {.op = vir::Op::Fadd,
         .words = "",
         .dwords = "",
         .qwords = "",
         .floats = "addps",
         .doubles = "addpd"},
        {.op = vir::Op::Fsub,
         .words = "",
         .dwords = "",
         .qwords = "",
         .floats = "subps",
         .doubles = "subpd"},
        {.op = vir::Op::Fmul,
         .words = "",
         .dwords = "",
         .qwords = "",
         .floats = "mulps",
         .doubles = "mulpd"},
        {.op = vir::Op::Fdiv,
         .words = "",
         .dwords = "",
         .qwords = "",
         .floats = "divps",
         .doubles = "divpd"},
        {.op = vir::Op::Fmin,
         .words = "",
         .dwords = "",
         .qwords = "",
         .floats = "minps",
         .doubles = "minpd"},
        {.op = vir::Op::Fmax,
         .words = "",
         .dwords = "",
         .qwords = "",
         .floats = "maxps",
         .doubles = "maxpd"},
    });
    for (const Row &row : rows) {
        if (row.op != in.op)
            continue;
        switch (in.type) {
        case vir::Type::I16x8:
            return row.words;
        case vir::Type::I32x4:
            return row.dwords;
        case vir::Type::I64x2:
            return row.qwords;
        case vir::Type::F32x4:
            return row.floats;
        case vir::Type::F64x2:
            return row.doubles;
        default:
            return "";
        }
    }
    return "";
}

/* next, an operation of 16 bytes, can have v in memory: 16 bytes there, aligned */
static bool reads_sse_operand(const vir::Function *f, uint32_t v,
                              const vir::Insn &next)
{
    if (next.op != vir::Op::X86) {
        const char *generic = x64_vir_vector_mnemonic(next);
        return *generic && next.a != next.b &&
               (next.b == v ||
                (next.a == v && x64_vir_vector_commutes(generic)));
    }
    if (vir::type_size(next.type) != 16 ||
        vir::type_size(f->insns[next.a].type) != 16 ||
        (next.c & (X64X86Shift | X64X86Unary | X64X86Table)) ||
        next.a == next.b)
        return false;
    const char *mnemonic = x64_x86_code_mnemonic(next.c);
    uint32_t count = 0;

    /* (a shift's count is no whole vector; a move or a conversion reads fewer bytes) */
    if (!strncmp(mnemonic, "mov", 3) || !strncmp(mnemonic, "cvt", 3) ||
        !strcmp(mnemonic, "insertps") ||
        x64_x86_shift_immediate_code(next.c, 0, &count))
        return false;
    return next.b == v || (next.a == v && x64_vir_vector_commutes(mnemonic));
}

/* an fma's operand in memory is a whole vector (lane 0), or one element of the fma's own width */
static bool fused_lane_fits(uint32_t flags, uint32_t lane)
{
    uint32_t own = 4;
    if ((flags & vir::VirInsnFlagDotLanes) == vir::VirInsnFlagDotQwords)
        own = 8;
    return !lane || lane == own;
}

/* Whether the vector v can be a memory operand of the instruction after it, its one reader: as
 * its second source, or either when they trade places; any of a fused multiply-add's three; the
 * last of the other operations of three.  lane: 0 for the whole vector in memory, else the bytes
 * of the element that is copied to every lane. */
bool x64_vir_next_reads_memory(X64VirContext *context, uint32_t b, uint32_t v,
                               uint32_t lane)
{
    const vir::Function *f = context->function;

    if (v + 1 >= f->blocks[b].first + f->blocks[b].insn_count ||
        context->uses[v] != 1 ||
        context->allocation->slot[v] != vir::BLOCK_NONE)
        return false;
    const vir::Insn &next = f->insns[v + 1];
    const uint32_t size = vir::type_size(f->insns[v].type);

    if (lane && size != 64)
        return false;
    if (next.op == vir::Op::X86Dot) {
        if (next.flags & vir::VirInsnFlagDotFma)
            return fused_lane_fits(next.flags, lane) &&
                   (next.a == v || next.b == v || next.c == v);
        /* (vpdpbusd reads its own width; the others of 256 bits are the zmm
           instruction, which would read 64) */
        return (size == 64 || (size == 32 && !next.flags)) && !lane &&
               next.c == v &&
               !(next.flags & (vir::VirInsnFlagDotMaskBlendPs |
                               vir::VirInsnFlagDotMaskBlendD));
    }
    if (size == 16)
        return reads_sse_operand(f, v, next);
    if (next.op != vir::Op::X86 || next.type != f->insns[v].type ||
        (next.c & (X64X86Shift | X64X86Unary | X64X86Immediate | X64X86Table)))
        return false;
    const char *mnemonic = x64_x86_code_mnemonic(next.c);
    uint32_t count = 0;

    /* (a compare on zmm goes through a mask; a shift's count is in xmm) */
    if (!strncmp(mnemonic, "pcmp", 4) ||
        x64_x86_shift_immediate_code(next.c, 0, &count))
        return false;
    if (lane && !x64_vir_vector_broadcasts(mnemonic, lane))
        return false;
    return next.b == v || (next.a == v && x64_vir_vector_commutes(mnemonic));
}

/* Constant splat v is read from the pool by its reader: the bytes of the element, else 0 */
uint32_t x64_vir_splat_fold(X64VirContext *context, uint32_t b, uint32_t v,
                            uint64_t pattern)
{
    if (!context->context->unit->options->opt)
        return 0;
    if (static_cast<uint32_t>(pattern) == pattern >> 32 &&
        x64_vir_next_reads_memory(context, b, v, 4))
        return 4;
    if (x64_vir_next_reads_memory(context, b, v, 8))
        return 8;
    return 0;
}

/* The broadcast after load v, its memory operand, is itself one of the instruction after that:
   the bytes of the element, else 0 */
uint32_t x64_vir_broadcast_embeds(X64VirContext *context, uint32_t b,
                                  uint32_t v, int base, int index)
{
    const vir::Insn &load = context->function->insns[v];
    const uint32_t lane = 1U << vir::insn_width_log2(load.flags);

    if (vir::type_is_vector(load.type) ||
        !x64_vir_next_reads_memory(context, b, v + 1, lane) ||
        !x64_vir_edits_spare(context, b, v + 2, base, index))
        return 0;
    return lane;
}

/* A pointer addition with one use, the next instruction's load or store address: it becomes
 * that instruction's memory operand, base register and index as the lowering has them */
bool x64_vir_memory_address_fold(X64VirContext *context, uint32_t b, uint32_t v,
                                 int base, int index)
{
    return v + 1 < context->function->blocks[b].first +
                       context->function->blocks[b].insn_count &&
           context->uses[v] == 1 &&
           context->allocation->slot[v] == vir::BLOCK_NONE &&
           context->function->insns[v + 1].a == v &&
           (context->function->insns[v + 1].op == vir::Op::Load ||
            context->function->insns[v + 1].op == vir::Op::Store) &&
           x64_vir_edits_spare(context, b, v + 1, base, index);
}

/* An indexed pointer addition v with one use, the next instruction's base, which adds a
 * constant *k and is the address of the load or store after it (codegen/vir/address-clone.cpp
 * puts them so): the three are one memory operand, base + index * scale + k */
bool x64::vir_memory_offset_fold(X64VirContext *context, uint32_t b, uint32_t v,
                                 int base, int index, int64_t *k)
{
    const vir::Function *f = context->function;

    return v + 2 < f->blocks[b].first + f->blocks[b].insn_count &&
           context->uses[v] == 1 &&
           context->allocation->slot[v] == vir::BLOCK_NONE &&
           f->insns[v + 1].op == vir::Op::Ptradd && f->insns[v + 1].a == v &&
           x64_vir_value_immediate(f, f->insns[v + 1].b, k) &&
           *k == static_cast<int32_t>(*k) &&
           x64_vir_edits_spare(context, b, v + 1, base, index) &&
           x64_vir_memory_address_fold(context, b, v + 1, base, index);
}

/* Whether scalar load v can be the memory operand of the broadcast after it (vpbroadcastd
 * (mem), %ymm): its only uses are that broadcast's, which reads as many bytes as it loads.
 * Nothing between may move the address registers. */
namespace x64
{
/* the bytes of one lane of broadcast mnemonic (pbroadcastd: 4), else 0 */
static int vir_broadcast_lane(const char *mnemonic)
{
    if (!strcmp(mnemonic, "broadcastss"))
        return 4;
    if (!strcmp(mnemonic, "broadcastsd") || !strcmp(mnemonic, "movq"))
        return 8;
    if (strncmp(mnemonic, "pbroadcast", 10) || strlen(mnemonic) != 11)
        return 0;
    switch (mnemonic[10]) {
    case 'b':
        return 1;
    case 'w':
        return 2;
    case 'd':
        return 4;
    case 'q':
        return 8;
    default:
        return 0;
    }
}

static bool vir_broadcast_load_fold(X64VirContext *context, uint32_t b,
                                    uint32_t v, int base, int index)
{
    const vir::Function *f = context->function;
    const vir::Insn *load = &f->insns[v];

    if ((load->flags & vir::VirInsnFlagVol) ||
        v + 1 >= f->blocks[b].first + f->blocks[b].insn_count ||
        context->allocation->slot[v] != vir::BLOCK_NONE ||
        !x64_vir_edits_spare(context, b, v + 1, base, index))
        return false;
    const vir::Insn *next = &f->insns[v + 1];

    if (next->op != vir::Op::X86 || !vir::type_is_vector(next->type) ||
        next->a != v)
        return false;
    uint32_t uses = 1;
    if (next->b == v)
        uses++;
    if (context->uses[v] != uses)
        return false;
    return vir_broadcast_lane(x64_x86_code_mnemonic(next->c)) ==
           1 << vir::insn_width_log2(load->flags);
}
} // namespace x64

/* v is a multiple of 16: an index scaled, a constant */
static bool vir_is_multiple_of_16(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if (in.op == vir::Op::Iconst)
        return !(x64_vir_constant_bits(&in) & 15);
    if (in.op == vir::Op::Mul)
        return x64_vir_value_immediate(f, in.b, &k) && !(k & 15);
    return in.op == vir::Op::Shl && x64_vir_value_immediate(f, in.b, &k) &&
           k >= 4;
}

/* the address v is aligned to 16 bytes by what it is made of: a variable of this unit that is, or a
   slot, and multiples of 16 */
static bool vir_address_is_aligned(const X64VirContext *context, uint32_t v)
{
    const vir::Function *f = context->function;

    while (f->insns[v].op == vir::Op::Ptradd) {
        if (!vir_is_multiple_of_16(f, f->insns[v].b))
            return false;
        v = f->insns[v].a;
    }
    const vir::Insn &base = f->insns[v];
    if ((base.op != vir::Op::Symaddr && base.op != vir::Op::Slotaddr) ||
        (x64_vir_constant_bits(&base) & 15))
        return false;
    if (base.op == vir::Op::Slotaddr)
        return f->slot[base.a].align >= 16;
    cc::Unit *c = context->context->compile_context;
    if (reference_kind(base.a) != CodegenReferenceSymbol ||
        codegen_symbol_needs_got(c, base.a))
        return false;
    const uint32_t symbol = reference_index(base.a);
    const SymbolInfo variable = SymbolInfo::of(c, symbol, false);
    return variable.kind == cc::AstSymbolKind::Variable &&
           (variable.flags & cc::AstSymbolFlagDefined) &&
           !(variable.flags & cc::AstSymbolFlagWeak) &&
           !variable.attributes->alias &&
           codegen_symbol_alignment(c, symbol) >= 16;
}

/* Whether load v, of 32 or 64 bytes or 16 aligned ones, can be the next instruction's memory
 * operand (VEX and EVEX ones need no alignment; x64_vir_next_reads_memory).
 * Nothing between may move the address registers. */
bool x64_vir_vector_load_fold(X64VirContext *context, uint32_t b, uint32_t v,
                              int base, int index)
{
    const vir::Function *f = context->function;
    const vir::Insn *load = &f->insns[v];

    if (load->type == vir::Type::F32 || load->type == vir::Type::F64) {
        if (x64::vir_broadcast_load_fold(context, b, v, base, index))
            return true;
        /* a scalar float read once by the next instruction's arithmetic: addss (mem), %xmm
           (SSE's scalar forms need no alignment) */
        /* (-O0 keeps clang's -O0 shape: a load of its own) */
        if (!context->context->unit->options->opt ||
            (load->flags & vir::VirInsnFlagVol) ||
            v + 1 >= f->blocks[b].first + f->blocks[b].insn_count ||
            context->uses[v] != 1 ||
            context->allocation->slot[v] != vir::BLOCK_NONE ||
            !x64_vir_edits_spare(context, b, v + 1, base, index))
            return false;
        const vir::Insn *use = &f->insns[v + 1];

        if (use->op == vir::Op::Fma) /* (one of its three, whichever) */
            return use->type == load->type &&
                   (use->a == v || use->b == v || use->c == v);
        if (!x64_vir_scalar_mnemonic(*use) || use->type != load->type ||
            use->a == use->b)
            return false;
        if (use->b == v)
            return true;
        return use->a == v &&
               (use->op == vir::Op::Fadd || use->op == vir::Op::Fmul);
    }
    if (!vir::type_is_vector(load->type))
        return x64::vir_broadcast_load_fold(context, b, v, base, index);
    /* (SSE's operands are aligned; -O0 has clang's loads) */
    return (vir::type_size(load->type) > 16 ||
            (context->context->unit->options->opt &&
             (vir::insn_align_log2(load->flags) >= 4 ||
              vir_address_is_aligned(context, load->a)))) &&
           !(load->flags & vir::VirInsnFlagVol) &&
           x64_vir_next_reads_memory(context, b, v, 0) &&
           x64_vir_edits_spare(context, b, v + 1, base, index);
}

/* The folds' contract: v is read once, by the next instruction of its block, as its first
   operand, it is never spilled, and the allocator puts nothing in front of that reader.  Then
   v's operands are still in their registers there and v itself need not be made.  (VIR's
   address-sink, -O0 and -O1, places an access's address chain so; -O2's passes keep a single-use
   address next to its access.) */
bool x64::vir_folds_into_next(X64VirContext *context, uint32_t b, uint32_t v)
{
    const vir::Function *f = context->function;

    return v + 1 < f->blocks[b].first + f->blocks[b].insn_count &&
           context->uses[v] == 1 &&
           context->allocation->slot[v] == vir::BLOCK_NONE &&
           f->insns[v + 1].a == v &&
           x64_vir_fold_edits_check(context, b, v + 1, X64RegisterNone);
}

bool x64_vir_memory_next_fold(X64VirContext *context, uint32_t b, uint32_t v)
{
    return x64::vir_folds_into_next(context, b, v) &&
           (context->function->insns[v + 1].op == vir::Op::Load ||
            context->function->insns[v + 1].op == vir::Op::Store);
}

/* Integer-address form of the same single memory consumer. */
/* k added to value index's constant (0 when it is not one) still fits a displacement */
bool x64::vir_offset_sum_fits(X64VirContext *context, uint32_t index, int64_t k)
{
    int64_t low = 0;

    x64_vir_value_immediate(context->function, index, &low);
    return low + k == static_cast<int32_t>(low + k);
}

bool x64_vir_memory_cast_fold(X64VirContext *context, uint32_t b, uint32_t v)
{
    const vir::Function *f = context->function;
    return f->insns[v].op == vir::Op::Add &&
           f->insns[v].type == vir::Type::I64 &&
           x64::vir_folds_into_next(context, b, v) &&
           f->insns[v + 1].op == vir::Op::I2p &&
           x64_vir_memory_next_fold(context, b, v + 1);
}

bool x64_vir_address_memory_fold(X64VirContext *context, uint32_t b, uint32_t v)
{
    return (context->function->insns[v].op == vir::Op::Ptradd &&
            x64_vir_memory_next_fold(context, b, v)) ||
           x64_vir_memory_cast_fold(context, b, v);
}

namespace x64
{
/* the block whose parameter v is (blocks are laid out in order) */
static uint32_t vir_parameter_block(const vir::Function *f, uint32_t v)
{
    uint32_t lo = 0, hi = f->block_count;

    while (lo < hi) { /* the last block that starts at or before v */
        uint32_t m = lo + (hi - lo) / 2;

        if (f->blocks[m].first <= v)
            lo = m + 1;
        else
            hi = m;
    }
    if (!lo || v - f->blocks[lo - 1].first >= f->blocks[lo - 1].parameter_count)
        return vir::BLOCK_NONE;
    return lo - 1;
}

/* block parameter v: every br into its block passes a value for which `holds` is true (a loop's
 * own value coming round again, origin, counts as one: what it is made of decides) */
template <typename Holds>
static bool vir_parameter_incoming_all(const vir::Function *f, uint32_t v,
                                       uint32_t origin, Holds holds)
{
    uint32_t b = vir_parameter_block(f, v);

    if (b == vir::BLOCK_NONE || !f->blocks[b].predecessor_count)
        return false;
    uint32_t pos = v - f->blocks[b].first;
    for (uint32_t j = 0; j < f->blocks[b].predecessor_count; j++) {
        const vir::Block *p =
            &f->blocks[f->extra[f->blocks[b].predecessor_first + j]];
        if (!p->insn_count)
            return false;
        const vir::Insn *t = &f->insns[p->first + p->insn_count - 1];
        if (t->op != vir::Op::Br || t->a != b || !t->c)
            return false;
        uint32_t arg = f->extra[t->c + pos];
        if (arg != origin && !holds(arg))
            return false;
    }
    return true;
}
} // namespace x64

/* v is a non-negative value of at most `width` bytes: a zero-extended load of no more bytes, or
 * an `and` with a mask that small.  The low `width` bytes of its register are then the value
 * whatever the upper bits of that register are. */
namespace x64
{
static bool vir_fits_unsigned(const vir::Function *f, uint32_t v,
                              uint32_t origin, unsigned width, unsigned depth);
} // namespace x64

bool x64_vir_value_fits_unsigned(const vir::Function *f, uint32_t v,
                                 unsigned width)
{
    return x64::vir_fits_unsigned(f, v, vir::BLOCK_NONE, width, 4);
}

namespace x64
{
static bool vir_fits_unsigned(const vir::Function *f, uint32_t v,
                              uint32_t origin, unsigned width, unsigned depth)
{
    const vir::Insn *i = &f->insns[v];
    int64_t mask = 0;

    if (i->op == vir::Op::Bparam) {
        if (!depth || (i->type != vir::Type::I32 && i->type != vir::Type::I64))
            return false;
        if (origin == vir::BLOCK_NONE)
            origin = v;
        return vir_parameter_incoming_all(f, v, origin, [&](uint32_t arg) {
            return vir_fits_unsigned(f, arg, origin, width, depth - 1);
        });
    }

    if (i->op == vir::Op::Load)
        return !(i->flags & (vir::VirInsnFlagMs | vir::VirInsnFlagVol)) &&
               (1u << vir::insn_width_log2(i->flags)) <= width &&
               (i->type == vir::Type::I32 || i->type == vir::Type::I64);
    if (i->op == vir::Op::And && (x64_vir_value_immediate(f, i->b, &mask) ||
                                  x64_vir_value_immediate(f, i->a, &mask)))
        return mask >= 0 && mask < (INT64_C(1) << (width * 8));
    return false;
}
} // namespace x64

namespace x64
{
static bool vir_upper_half_is_clear(const vir::Function *f, uint32_t v,
                                    uint32_t origin, unsigned depth);

/* An IR i32 does not itself guarantee zero upper bits: parameters, calls,
 * signed narrow loads and identity truncations can retain arbitrary bits. */
static bool vir_upper_half_is_clear(const vir::Function *f, uint32_t v,
                                    uint32_t origin, unsigned depth)
{
    const vir::Insn *i = &f->insns[v];
    if (i->type != vir::Type::I32)
        return false;
    switch (i->op) {
    case vir::Op::Bparam:
        if (!depth)
            return false;
        if (origin == vir::BLOCK_NONE)
            origin = v;
        return vir_parameter_incoming_all(f, v, origin, [&](uint32_t arg) {
            return vir_upper_half_is_clear(f, arg, origin, depth - 1);
        });
    case vir::Op::Iconst:
        return !(i->b >> 31);
    case vir::Op::Trunc: /* (the register keeps the i64: its high half) */
        return f->insns[i->a].op == vir::Op::Crc32c64 || /* CRC32Q clears it */
               vir::value_leading_zero_bits(f, i->a, 24) >= 32;
    case vir::Op::Load:
    case vir::Op::Ext:
        return !(i->flags & vir::VirInsnFlagMs);
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Shl: /* (shll, shrl, sarl and their x forms write 32 bits) */
    case vir::Op::Lshr:
    case vir::Op::Ashr:
    case vir::Op::Neg:
    case vir::Op::Not:
    case vir::Op::Select: /* (cmovl writes 32 bits either way) */
    case vir::Op::Icmp:
    case vir::Op::Fcmp:
    case vir::Op::F2s:
    case vir::Op::F2u:
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
    case vir::Op::Srem:
    case vir::Op::Urem:
    case vir::Op::Smulhi:
    case vir::Op::Umulhi:
    case vir::Op::Addc:
    case vir::Op::Subb:
    case vir::Op::Carry:
    case vir::Op::Popcnt:
    case vir::Op::Bswap:
    case vir::Op::Rotl:
    case vir::Op::X86: /* (movmskps and its kin, a ptest's movzbl) */
        return true;
    case vir::Op::Bitcast:
        return vir::register_class(f->insns[i->a].type);
    default:
        return false;
    }
}
namespace
{

/* the value whose register holds v's bits: under casts between vectors of one size, and when
   `scalar` allows it for a float that is a vector's low lane and for the low half of 64 bits, unless
   f->scratch says that the half stays; v itself when it is no copy */
uint32_t copied_value(const vir::Function *f, uint32_t v, bool scalar)
{
    for (;;) {
        const vir::Insn &in = f->insns[v];
        const bool cast =
            in.op == vir::Op::I2p || in.op == vir::Op::P2i ||
            (in.op == vir::Op::Bitcast && vir::type_is_vector(in.type) &&
             vir::type_is_vector(f->insns[in.a].type));
        const bool low = scalar && in.op == vir::Op::Vextract && !in.b &&
                         vir::register_class(in.type);
        const bool half =
            scalar && in.op == vir::Op::Trunc && in.type == vir::Type::I32 &&
            f->insns[in.a].type == vir::Type::I64 && !f->scratch[v];

        if (!cast && !low && !half)
            return v;
        v = in.a;
    }
}

/* in reads the low part of a register, whatever is above it, and its own type says how much (a
   store and a compare are marked) */
bool reads_low_part(const vir::Function *f, const vir::Insn &in)
{
    switch (in.op) {
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
        return !vir::type_is_vector(in.type);
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        return in.type == vir::Type::I32;
    case vir::Op::
        Store: /* (of a float, or of a number of 32 bits: its flags have the width) */
        return !vir::type_is_vector(f->insns[in.b].type) &&
               (vir::register_class(f->insns[in.b].type) ||
                f->insns[in.b].type == vir::Type::I32);
    case vir::Op::Icmp:
        return f->insns[in.a].type == vir::Type::I32;
    default:
        return false;
    }
}

/* f->scratch: the values that something reads, but for those that need the low part alone, when
   `whole` asks for the others */
void readers_mark(vir::Function *f, bool whole)
{
    memset(f->scratch, 0, size_t{f->insn_count} * 4);
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {

        if (whole && reads_low_part(f, f->insns[i]))
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[i], false);
        for (uint32_t *p = nullptr; (p = vir::operand_iterator_next(&it));)
            f->scratch[*p] = 1;
    }
}

} // namespace

/* No pass moves accesses any more.  What is left of an atomic load, and of a store that is not
   sequentially consistent, is an ordinary mov (Intel's manual, volume 3, "Memory Ordering":
   loads are not reordered with loads, nor stores with stores or older loads): it takes the addresses and the immediates that one does.
   Volatile, since each is performed once. */
void x64_vir_atomics_plain(vir::Function *f)
{
    constexpr uint16_t weaker =
        vir::VirInsnFlagRelaxed | vir::VirInsnFlagRelease;

    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn &in = f->insns[i];

        if (in.op == vir::Op::Aload)
            in.op = vir::Op::Load;
        else if (in.op == vir::Op::Astore && (in.flags & weaker))
            in.op = vir::Op::Store;
        else
            continue;
        in.flags =
            static_cast<uint16_t>((in.flags & ~weaker) | vir::VirInsnFlagVol);
    }
}

/* A cast between vectors, or between a pointer and a number, is no instruction, but its result is a
   value of its own to the allocator:
   where both live on, a second register and a copy.  What reads the cast reads what it casts
   (arm64 does so with i2p and p2i too), a scalar operation the vector that its operand is the low lane
   of.  So is the low half of a number (a counter of 64 bits that a sum reads as an int): what reads
   it reads the number, when that leaves no reader of the half, else both registers live on.  The types no longer fit after this, which only the lowering sees. */
void x64_vir_copies_bypass(vir::Function *f)
{
    bool changed = false;

    readers_mark(f, true);
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const bool scalar = reads_low_part(f, f->insns[i]);

        if (scalar && f->insns[i].op == vir::Op::Icmp)
            f->insns[i].flags |= vir::VirInsnFlagLowHalf;

        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[i], false);
        for (uint32_t *p = nullptr; (p = vir::operand_iterator_next(&it));) {
            const uint32_t v = copied_value(f, *p, scalar);
            changed |= v != *p;
            *p = v;
        }
        if (scalar && f->insns[i].op == vir::Op::Store &&
            vir::type_is_vector(f->insns[f->insns[i].b].type))
            f->insns[i].flags |= vir::VirInsnFlagLowLane;
    }
    if (!changed)
        return;
    /* (a variable that was a copy nothing reads now is in what it was a copy of) */
    if (f->debug_value_count)
        readers_mark(f, false);
    for (auto &record : common::vspan(f->debug_values, f->debug_value_count))
        if (record.value && !f->scratch[record.value])
            record.value = copied_value(f, record.value, true);
    vir::dead_values_remove(f);
    vir::function_compact(f);
}

/* v, an i64 lshr by a constant k below 32 whose one use is the next instruction, an and
   with a constant below 2^(32-k): a 32-bit shift gives the bits the and keeps (and clears the
   rest); *k its count */
bool vir_shift_is_narrow(X64VirContext *context, uint32_t b, uint32_t v,
                         int64_t *k)
{
    const vir::Function *f = context->function;
    const vir::Insn *i = &f->insns[v];
    int64_t m = 0;

    return i->op == vir::Op::Lshr && i->type == vir::Type::I64 &&
           x64_vir_value_immediate(f, i->b, k) && *k > 0 && *k < 32 &&
           v + 1 < f->blocks[b].first + f->blocks[b].insn_count &&
           context->uses[v] == 1 &&
           context->allocation->slot[v] == vir::BLOCK_NONE &&
           f->insns[v + 1].op == vir::Op::And && f->insns[v + 1].a == v &&
           x64_vir_value_immediate(f, f->insns[v + 1].b, &m) && m >= 0 &&
           m < INT64_C(1) << (32 - *k);
}

/* v, the bswap.i32 of a number of 16 bits, is read by the next instruction alone, which shifts the
   two bytes down: rorw swaps them in place */
bool vir_half_is_swapped(const X64VirContext *context, uint32_t b, uint32_t v)
{
    const vir::Function *f = context->function;
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if (in.op != vir::Op::Bswap || in.type != vir::Type::I32 ||
        v + 1 >= f->blocks[b].first + f->blocks[b].insn_count)
        return false;
    const vir::Insn &shift = f->insns[v + 1], &half = f->insns[in.a];
    return context->uses[v] == 1 &&
           context->allocation->slot[v] == vir::BLOCK_NONE &&
           shift.op == vir::Op::Lshr && shift.a == v &&
           x64_vir_value_immediate(f, shift.b, &k) && k == 16 &&
           half.op == vir::Op::Load && !(half.flags & vir::VirInsnFlagMs) &&
           vir::insn_width_log2(half.flags) == 1;
}

/* v, the low 32 bits of a value with zeros above, is read by the next instruction alone, which
   shifts them down: a shift of 32 bits reads no more than those and writes the zeros */
bool vir_extension_is_shifted(const X64VirContext *context, uint32_t b,
                              uint32_t v)
{
    const vir::Function *f = context->function;
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if (v + 1 >= f->blocks[b].first + f->blocks[b].insn_count)
        return false;
    const vir::Insn &shift = f->insns[v + 1];
    return in.op == vir::Op::Ext && in.type == vir::Type::I64 &&
           !(in.flags & vir::VirInsnFlagMs) &&
           vir::insn_width_log2(in.flags) == 2 && context->uses[v] == 1 &&
           context->allocation->slot[v] == vir::BLOCK_NONE &&
           shift.op == vir::Op::Lshr && shift.a == v &&
           x64_vir_value_immediate(f, shift.b, &k) && k > 0 && k < 32;
}

namespace
{
static constexpr uint32_t RMW_ADDRESS_INSNS =
    6; /* address-sink's chains are no longer */

/* x and y compute the same address: one value, or equal pure instructions of equal operands */
bool vir_address_same(const X64VirContext *context, uint32_t x, uint32_t y,
                      uint32_t depth)
{
    const vir::Function *f = context->function;
    int64_t j = 0, k = 0;

    if (x == y)
        return true;
    if (x64_vir_value_immediate(f, x, &j))
        return x64_vir_value_immediate(f, y, &k) && j == k;
    const vir::Insn *a = &f->insns[x], *c = &f->insns[y];
    if (!depth || a->op != c->op || a->type != c->type || a->flags != c->flags)
        return false;
    switch (a->op) {
    case vir::Op::I2p:
        return vir_address_same(context, a->a, c->a, depth - 1);
    case vir::Op::Add:
    case vir::Op::Mul:
    case vir::Op::Shl:
    case vir::Op::Ptradd:
        return vir_address_same(context, a->a, c->a, depth - 1) &&
               vir_address_same(context, a->b, c->b, depth - 1);
    default:
        return false;
    }
}

/* how many instructions from `first` on y's computation holds */
uint32_t vir_address_clone_count(const X64VirContext *context, uint32_t first,
                                 uint32_t y, uint32_t depth)
{
    const vir::Function *f = context->function;

    if (y < first || y >= f->insn_count || !depth)
        return 0;
    const vir::Insn *c = &f->insns[y];
    uint32_t n = 1 + vir_address_clone_count(context, first, c->a, depth - 1);

    if (c->op != vir::Op::I2p)
        n += vir_address_clone_count(context, first, c->b, depth - 1);
    return n;
}

/* instruction v is `result` against 0, a question that the zero or the sign flag of the op that made it answers */
bool compares_result_with_zero(const vir::Function *f, uint32_t result,
                               uint32_t v)
{
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if (in.op != vir::Op::Icmp || in.a != result ||
        !x64_vir_value_immediate(f, in.b, &k) || k)
        return false;
    const vir::IntCondition condition = vir::int_condition(&in);
    return (condition == vir::IntCondition::Eq ||
            condition == vir::IntCondition::Ne ||
            condition == vir::IntCondition::Slt ||
            condition == vir::IntCondition::Sge);
}
} // namespace

/* The store, as an index, when v is a load whose only use is the add, sub, and, or or xor after it with a constant or register
 * (the load its first source for a sub), and whose only use is the store after that, of no more
 * bytes than the load read, to the same address: no volatile access, no edit of the allocator
 * between them.  A narrow store of a wider op writes the same low bytes as the narrow op.
 * The op's result may have a second use, a compare with 0 next to the store that asks what the flags of an op of
 * that width say (`--o->references == 0`): *compare, else 0. */
uint32_t vir_rmw_match(X64VirContext *context, uint32_t b, uint32_t v,
                       uint32_t *compare)
{
    *compare = 0;
    const vir::Function *f = context->function;
    const vir::Insn *load = &f->insns[v];

    if (load->op != vir::Op::Load ||
        (load->type != vir::Type::I32 && load->type != vir::Type::I64) ||
        (load->flags & vir::VirInsnFlagVol) || context->uses[v] != 1 ||
        context->allocation->slot[v] != vir::BLOCK_NONE ||
        v + 2 >= f->blocks[b].first + f->blocks[b].insn_count)
        return 0;
    const vir::Insn *op = &f->insns[v + 1], *store = &f->insns[v + 2];
    bool commutes = op->op == vir::Op::Add || op->op == vir::Op::And ||
                    op->op == vir::Op::Or || op->op == vir::Op::Xor;
    int64_t k = 0;

    if (!commutes && op->op != vir::Op::Sub)
        return 0;
    const bool is_compared = context->uses[v + 1] == 2;
    if (op->type != load->type || op->a == op->b ||
        (context->uses[v + 1] != 1 && !is_compared) ||
        context->allocation->slot[v + 1] != vir::BLOCK_NONE ||
        !(op->a == v || (commutes && op->b == v)) || (op->b == v && !commutes))
        return 0;
    /* (address-sink and address cloning give the store a computation of its own, equal to
       the load's: skip over it, each of its instructions read once) */
    uint32_t first = v + 2, end = f->blocks[b].first + f->blocks[b].insn_count;

    if (is_compared && compares_result_with_zero(f, v + 1, v + 2))
        *compare = first++;
    uint32_t at = first;
    while (at < end && at - first < RMW_ADDRESS_INSNS &&
           f->insns[at].op != vir::Op::Store) {
        if (context->uses[at] != 1 ||
            context->allocation->slot[at] != vir::BLOCK_NONE)
            return 0;
        at++;
    }
    if (at >= end)
        return 0;
    store = &f->insns[at];
    /* (the clones are the skipped instructions: one outside the store's address would be
       dropped) */
    if (at != first &&
        (!vir_address_same(context, load->a, store->a, RMW_ADDRESS_INSNS) ||
         vir_address_clone_count(context, first, store->a, RMW_ADDRESS_INSNS) !=
             at - first))
        return 0;
    /* (the width of the store selected, not of the address clone in front of it) */
    unsigned width = 1u << vir::insn_width_log2(store->flags);
    if (store->op != vir::Op::Store || (store->flags & vir::VirInsnFlagVol) ||
        (at == first && store->a != load->a) || store->b != v + 1 ||
        vir::type_is_vector(f->insns[v + 1].type) ||
        width > (1u << vir::insn_width_log2(load->flags)) ||
        width > static_cast<unsigned>(x64_vir_type_size(load->type)))
        return 0;
    uint32_t last = at;
    if (is_compared) {
        if (!*compare && at + 1 < end &&
            compares_result_with_zero(f, v + 1, at + 1))
            *compare = last = at + 1;
        if (!*compare ||
            width != static_cast<unsigned>(x64_vir_type_size(op->type)))
            return 0;
    }
    uint32_t other = op->b;
    if (op->b == v)
        other = op->a;
    if (x64_vir_value_immediate(f, other, &k) &&
        (op->b == v || (width == 8 && k != static_cast<int32_t>(k))))
        return 0;
    for (uint32_t m = v + 1; m <= last; m++)
        if (!x64_vir_fold_edits_check(context, b, m, X64RegisterNone))
            return 0;
    return at;
}

namespace
{
/* the instruction of block b after v that reads v (v has one use there), or 0 */
uint32_t vir_block_reader(vir::Function *f, uint32_t b, uint32_t v)
{
    uint32_t end = f->blocks[b].first + f->blocks[b].insn_count;

    for (uint32_t q = v + 1; q < end; q++) {
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[q], false);
        for (uint32_t *p = nullptr; (p = vir::operand_iterator_next(&it));)
            if (*p == v)
                return q;
    }
    return 0;
}

bool vir_value_read_once(const X64VirContext *context, uint32_t v)
{
    return context->uses[v] == 1 &&
           context->allocation->slot[v] == vir::BLOCK_NONE;
}
} // namespace

/* whether pointer p may be to a slot of f's frame; one that comes out of memory or a call is not,
   as a call that could be a tail call has no slot whose address went there */
static bool pointer_may_be_to_frame(const vir::Function *f, uint32_t p)
{
    while (f->insns[p].op == vir::Op::Ptradd)
        p = f->insns[p].a;
    const vir::Op op = f->insns[p].op;
    return op != vir::Op::Param && op != vir::Op::Load &&
           op != vir::Op::Symaddr && op != vir::Op::Call;
}

/* in puts zero into the upper 8 bytes of a vector of 16, which takes no register for it */
bool vir_clears_upper_lane(const vir::Function *f, const vir::Insn &in)
{
    if (in.op != vir::Op::Vinsert || in.c != 1 ||
        vir::type_size(vir::type_element(in.type)) != 8)
        return false;
    const vir::Insn &upper = f->insns[in.b];
    return (upper.op == vir::Op::Iconst || upper.op == vir::Op::Fconst) &&
           !x64_vir_constant_bits(&upper);
}

/* in may be no instruction, when its result has the register of its first operand: a conversion
   that keeps the bits, or an operation with the constant that changes nothing (passes leave
   `ptradd p, 0` behind) */
static bool may_be_no_instruction(const vir::Function *f, const vir::Insn &in)
{
    int64_t identity = 0;
    int64_t k = 0;

    switch (in.op) {
    case vir::Op::Trunc:
    case vir::Op::Bitcast:
    case vir::Op::P2i:
    case vir::Op::I2p:
        return true;
    case vir::Op::Ext:
        return vir::insn_width_log2(in.flags) >= 2;
    case vir::Op::Mul:
        identity = 1;
        break;
    case vir::Op::And:
        identity = -1;
        break;
    case vir::Op::Add:
    case vir::Op::Ptradd:
    case vir::Op::Sub:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        break;
    default:
        return false;
    }
    return x64_vir_value_immediate(f, in.b, &k) && k == identity;
}

/* br, which reads x, passes it to the `ibr` that is all of a block (its copy stands behind the br's moves: layout.cpp),
   and passes it once */
static bool vir_is_jump_target(const X64VirContext *context,
                               const vir::Insn &br, uint32_t x)
{
    const vir::Function *f = context->function;
    const vir::Block &to = f->blocks[br.a];
    const vir::Insn &jump = f->insns[to.first + to.parameter_count];

    if (to.insn_count != to.parameter_count + 1U || jump.op != vir::Op::Ibr ||
        jump.a < to.first || jump.a >= to.first + to.parameter_count ||
        !vir_value_read_once(context, jump.a))
        return false;
    return f->extra[br.c + (jump.a - to.first)] == x;
}

bool vir_extension_is_unread(X64VirContext *context, uint32_t b, uint32_t v)
{
    vir::Function *f = context->function;

    if (!context->ret32 || vir::insn_width_log2(f->insns[v].flags) != 2 ||
        !vir_value_read_once(context, v))
        return false;
    const uint32_t reader = vir_block_reader(f, b, v);
    return reader && f->insns[reader].op == vir::Op::Ret;
}

bool vir_value_dies_at_reader(X64VirContext *context, uint32_t b, uint32_t v)
{
    vir::Function *f = context->function;

    /* (a reader that is no instruction leaves v in the register that its own readers read:
       each of those must be read once too) */
    for (uint32_t x = v;;) {
        if (!vir_value_read_once(context, x))
            return false;
        uint32_t reader = vir_block_reader(f, b, x);
        if (!reader)
            return false;
        vir::Op op = f->insns[reader].op;
        /* (a switch lowered as a chain compares its selector once per case) */
        if (op == vir::Op::Switch)
            return false;
        /* (a tail call jumps when the frame is gone, and a signal handler may have written there:
           its target is not read from the frame) */
        if (op == vir::Op::Call && f->insns[v].op == vir::Op::Load &&
            pointer_may_be_to_frame(f, f->insns[v].a) &&
            virbuild_call_is_sibling(context->context, f, context->ret32,
                                     context->tail, b, reader))
            return false;
        if (op == vir::Op::Br &&
            vir_is_jump_target(context, f->insns[reader], x))
            return true;
        /* (a block argument: the edge's copy to the parameter's register reads v, and v's
           register stays live when the parameter lives in it: a loop's invariant) */
        if (op == vir::Op::Br || op == vir::Op::Invoke || op == vir::Op::Ibr ||
            op == vir::Op::Asmgoto ||
            (op == vir::Op::Brif && f->insns[reader].a != x))
            return false;
        if (!may_be_no_instruction(f, f->insns[reader]))
            return true;
        x = reader;
    }
}
} // namespace x64

bool x64_vir_value_upper_half_is_clear(const vir::Function *f, uint32_t v)
{
    return x64::vir_upper_half_is_clear(f, v, vir::BLOCK_NONE, 4);
}

/* Whether an i32 holder already has the physical sign extension required
 * by a signed index. A 4-byte spill reload destroys a negative sign extension. */
bool x64_vir_value_is_sign_extended(X64VirContext *context, uint32_t v)
{
    const vir::Insn *source = &context->function->insns[v];
    /* (an i64 load or ext that sign-extends 4 bytes or fewer is movslq or movsbq: its
       register is the 64-bit value; -O0's array index, ext.4s of a load.4s of the index) */
    if (source->type != vir::Type::I32 && source->type != vir::Type::I64)
        return false;
    if ((source->op == vir::Op::Load || source->op == vir::Op::Ext) &&
        (source->flags & vir::VirInsnFlagMs) &&
        vir::insn_width_log2(source->flags) <= 2 &&
        context->allocation->slot[v] == vir::BLOCK_NONE)
        return true;
    return x64_vir_value_upper_half_is_clear(context->function, v) &&
           !(vir::value_possible_bits(context->function, v, 8) >> 31);
}

/* Fold a frame operand into the memory record. Keeping it as a frame
 * reference lets frame layout select the base even for realigned locals. */
namespace x64
{
bool vir_store_immediate(const vir::Function *f, const vir::Insn *i,
                         int64_t *value)
{
    int64_t k = 0;

    if (i->op != vir::Op::Store || !x64_vir_value_immediate(f, i->b, &k))
        return false;
    unsigned width = 1u << vir::insn_width_log2(i->flags);
    if (width == 1)
        k = static_cast<int8_t>(k);
    else if (width == 2)
        k = static_cast<int16_t>(k);
    if (value)
        *value = k;
    return true;
}

bool vir_is_direct_operand(const X64VirContext *context, const vir::Function *f,
                           uint32_t value, bool is_integer_load)
{
    const vir::Insn *addr = &f->insns[value];

    if (x64_vir_is_frame_operand(f, value))
        return true;
    if (!context || addr->op != vir::Op::Symaddr)
        return false;
    cc::Unit *c = context->context->compile_context;
    const uint32_t kind = reference_kind(addr->a);
    /* %fs:x@TPOFF; initial-exec takes a register for the offset, which a load has */
    const bool is_thread = !target_is_windows(c) &&
                           (kind == CodegenReferenceTlsLe ||
                            (kind == CodegenReferenceTlsIe && is_integer_load));
    if (!is_thread &&
        (kind >= CodegenReferenceTlsLe || codegen_symbol_needs_got(c, addr->a)))
        return false;
    int64_t offset = x64_vir_constant_bits(addr);
    return offset >= INT32_MIN / 2 && offset <= INT32_MAX / 2;
}
} // namespace x64

CodegenLvalue x64_vir_memory_operand(X64VirContext *context, uint32_t value,
                                     int reg)
{
    const vir::Insn *addr = &context->function->insns[value];
    if (x64_vir_is_frame_operand(context->function, value))
        return VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueFrame,
                           .offset = context->slot[addr->a] +
                                     x64_vir_constant_bits(addr));
    /* (whether an initial-exec one is, its user has decided: it has a register otherwise) */
    if (x64::vir_is_direct_operand(context, context->function, value,
                                   reg == X64RegisterNone)) {
        codegen_reference_note(context->context, addr->a);
        return VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueSymbol,
                           .reference = addr->a,
                           .offset = x64_vir_constant_bits(addr));
    }
    return VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueRegister,
                       .register_number = (uint8_t)(reg));
}

/* address is in a slot whose last writes were of eight bytes each */
static bool x64_vir_slot_has_words(const X64VirContext *context,
                                   uint32_t address)
{
    const vir::Insn &at = context->function->insns[address];
    return at.op == vir::Op::Slotaddr &&
           (context->slots_of_words[at.a / 64 % 2] >> at.a % 64 & 1);
}

/* A load is served from the store buffer when one store wrote all of it, and waits for the cache
 * otherwise, a dozen cycles.  So a copy of 16 bytes that were just written as two halves (an
 * __int128, a pointer and a length) goes by halves too, and what it wrote is again such an object.
 * Which slots are is noted in the order of the code, as the stores and copies are lowered. */
static bool x64_vir_copies_words(const X64VirContext *context,
                                 const vir::Insn &in)
{
    return in.op == vir::Op::Memcpy &&
           x64_vir_constant_bits(&context->function->insns[in.c]) == 16 &&
           x64_vir_slot_has_words(context, in.b);
}

void x64_vir_words_note(X64VirContext *context, const vir::Insn &in)
{
    const vir::Insn &to = context->function->insns[in.a];

    if (to.op != vir::Op::Slotaddr)
        return;
    const bool words =
        (in.op == vir::Op::Store && vir::insn_width_log2(in.flags) == 3) ||
        x64_vir_copies_words(context, in);
    uint64_t &noted = context->slots_of_words[to.a / 64 % 2];
    const uint64_t bit = uint64_t{1} << to.a % 64;
    noted &= ~bit;
    if (words)
        noted |= bit;
}

/* Small constant blocks do not need REP's fixed registers or their clobbers.
 * SSE2 handles complete 16-byte pieces; scalar tails never overread. */
void x64_vir_memory_block_lower(X64VirContext *context, const vir::Insn *i,
                                int dst, int src)
{
    CodegenContext *e = context->context;
    auto n = static_cast<uint64_t>(
        x64_vir_constant_bits(&context->function->insns[i->c]));
    bool copy = i->op == vir::Op::Memcpy;
    /* (-mgeneral-regs-only, -mno-sse: 8-byte moves through a general register) */
    const bool words = x64_vir_copies_words(context, *i);
    bool vector = !x64_target_has_no_simd(e) && !words;
    if (!copy) {
        if (n >= 16 && vector)
            x64_record_emit_three_registers(e, X64OpFxor, 16, Xmm0 + 14,
                                            Xmm0 + 14, Xmm0 + 14);
        if (n & 15 || !vector)
            x64_record_emit_move_immediate(e, context->general_temporary, 0);
    }
    CodegenLvalue to = x64_vir_memory_operand(context, i->a, dst),
                  from = {.kind = 0};
    if (copy)
        from = x64_vir_memory_operand(context, i->b, src);
    for (uint64_t off = 0; off < n;) {
        unsigned width = 0;
        /* a 32-byte vector read back whole (an AVX intrinsic's operand) must
           not come from narrower stores: they do not forward */
        if (vector && context->avx && n - off >= 32) {
            width = 32;
        } else if (vector && n - off >= 16) {
            width = 16;
        } else if (n - off >= 8) {
            width = 8;
        } else if (n - off >= 4) {
            width = 4;
        } else if (n - off >= 2) {
            width = 2;
        } else {
            width = 1;
        }
        int scratch = 0;
        if (width >= 16) {
            scratch = Xmm0 + 14;
        } else {
            scratch = context->general_temporary;
        }

        if (copy)
            x64_record_emit_memory(e, X64OpLd, static_cast<int>(width), scratch,
                                   &from, false);
        x64_record_emit_memory(e, X64OpSt, static_cast<int>(width), scratch,
                               &to, false);
        from.offset += width;
        to.offset += width;
        off += width;
    }
}

/* the `and` just emitted made `value`, which nothing reads but a condition in block b: a test, which writes no
   register and needs no copy of an operand that lives on.  Only for a value of b's own: b may be a loop that is
   lowered right behind the `and`, and its next round reads the register again */
static void and_made_test(X64VirContext *context, uint32_t b, uint32_t value,
                          Record *made)
{
    const vir::Block &block = context->function->blocks[b];

    if (value < block.first || value >= block.first + block.insn_count ||
        context->uses[value] != 1 ||
        context->allocation->slot[value] != vir::BLOCK_NONE)
        return;
    made->registers[0] = X64RegisterNone;
    if (made->opcode == X64OpAnd) {
        made->opcode = X64OpTestr;
    } else {
        made->opcode = X64OpTesti;
        /* (the same flags from fewer bytes, as long as the sign stays 0) */
        if (made->immediate >= 0 && made->immediate <= INT8_MAX)
            made->size = 1;
        else if (made->immediate >= 0 && made->size == 8)
            made->size = 4;
    }
    virbuild_value_unwritten(&context->drv, value);
}

/*
 * Whether the last record computed reg, which holds `value`, and its flags answer `reg CONDITION constant`: *condition
 * is then the condition to ask them for.  Moves of other registers may be behind it, a label may not.
 *   - a bitwise operation leaves what `test reg, reg` does;
 *   - an addition or subtraction, compared with 0: equal and unequal, and an order by the sign
 *     alone (the overflow flag is the addition's), or any signed one when it cannot overflow;
 *   - a step of -1, compared with -1: the borrow, or the missing carry, of a counter that was 0.
 */
bool x64_vir_flags_are_of_result(X64VirContext *context, uint32_t b,
                                 uint32_t value, int reg, int size,
                                 int64_t constant, uint8_t *condition)
{
    const CodegenContext *e = context->context;

    if (!e->x64_context->record_count)
        return false;
    /* (a select's constants stand between: what leaves the flags and reg alone) */
    constexpr uint32_t BETWEEN_MAX = 4;
    uint32_t at = e->x64_context->record_count - 1;
    for (uint32_t passed = 0; at && passed < BETWEEN_MAX; at--, passed++) {
        const Record &between = e->x64_context->records[at];
        if ((between.opcode != X64OpMovi && between.opcode != X64OpMov) ||
            between.registers[0] == reg)
            break;
    }
    Record *last = &e->x64_context->records[at];
    if (last->registers[0] != reg || last->size != size)
        return false;
    const uint8_t asked = *condition;
    const bool equality = asked == X64ConditionE || asked == X64ConditionNe;
    switch (last->opcode) {
    case X64OpAnd:
    case X64OpAndi:
        if (constant)
            return false;
        and_made_test(context, b, value, last);
        return true;
    case X64OpAndn:
    case X64OpOr:
    case X64OpXor:
        return !constant;
    case X64OpBlsi:
    case X64OpBlsr: /* (its carry says that the operand was 0) */
        return !constant && equality;
    case X64OpAddi:
    case X64OpSubi: {
        /* (into another register it becomes a lea) */
        if (last->registers[1] != reg || !last->immediate)
            return false;
        const bool subtracts = last->opcode == X64OpSubi;
        if (constant == -1 && equality &&
            ((subtracts && last->immediate == 1) ||
             (!subtracts && last->immediate == -1))) {
            if ((asked == X64ConditionE) == subtracts)
                *condition = X64ConditionB;
            else
                *condition = X64ConditionAe;
            return true;
        }
        break;
    }
    case X64OpAdd:
    case X64OpSub:
        if (last->registers[1] != reg)
            return false;
        break;
    default:
        return false;
    }
    if (constant)
        return false;
    /* (a - b made as -b + a, or a + -b as a - b, overflows elsewhere when b is the least number;
       so does adding that as a constant.  The low half of a longer sum may overflow) */
    const vir::Insn &sum = context->function->insns[value];
    if ((asked == X64ConditionG || asked == X64ConditionLe) &&
        ((sum.op == vir::Op::Sub && last->opcode != X64OpAdd) ||
         (sum.op == vir::Op::Add && last->opcode != X64OpSub)) &&
        (sum.flags & vir::VirInsnFlagNsw) &&
        x64_vir_type_size(sum.type) == size && last->immediate != INT32_MIN)
        return true;
    if (asked == X64ConditionL)
        *condition = X64ConditionS;
    else if (asked == X64ConditionGe)
        *condition = X64ConditionNs;
    else
        return equality;
    return true;
}

/* what may stand between a compare and what reads its flags: no instruction of these is one that
   the check of the records below does not see */
static bool flags_may_pass(const vir::Insn &between)
{
    switch (between.op) {
    case vir::Op::Ptradd:
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Load:
    case vir::Op::Store:
    case vir::Op::Ext:
    case vir::Op::Trunc:
        return true;
    case vir::Op::Select:
        return !vir::register_class(between.type);
    default:
        return false;
    }
}

/* whether a record behind the compare's setcc reads its register (a copy of the allocator's) */
static bool setcc_is_read(const X64VirContext *context)
{
    const CodegenContext *e = context->context;
    const Record *records = e->x64_context->records;
    const uint64_t result = uint64_t{1}
                            << records[context->setcc_record].registers[0];

    for (uint32_t k = context->setcc_record + 1;
         k < e->x64_context->record_count; k++)
        if (x64_record_effects(e, &records[k]).used & result)
            return true;
    return false;
}

/* the setcc of value, the last one made, goes: what reads value reads the flags */
void x64::vir_setcc_take_back(X64VirContext *context, uint32_t value)
{
    X64LoweringContext *x = context->context->x64_context;
    const uint32_t setcc = context->setcc_record;

    memmove(&x->records[setcc], &x->records[setcc + 1],
            (x->record_count - setcc - 1) * sizeof(Record));
    x->record_count--;
    codegen::debug_rows_record_delete(context->context, setcc);
    virbuild_value_unwritten(&context->drv, value);
}

uint8_t x64_vir_condition_lower(X64VirContext *context, uint32_t b, uint32_t v,
                                uint32_t value, int reg)
{
    CodegenContext *e = context->context;
    bool flags = context->compare_condition == value &&
                 context->compare_block == b && v > value;
    /* (an increment sunk behind the compare, a select on the same one; the loop below checks what
       they do to the flags) */
    uint32_t reads = 1;
    for (uint32_t k = value + 1; flags && k < v; k++) {
        const vir::Insn &between = context->function->insns[k];

        flags = flags_may_pass(between);
        /* (if the flags hold at v they held here, and the select read them too) */
        if (between.op == vir::Op::Select && between.a == value)
            reads++;
    }
    uint8_t cc = X64ConditionNe;
    if (flags) {
        for (uint32_t k = context->setcc_record + 1;
             k < e->x64_context->record_count; k++)
            if (x64_record_effects(e, &e->x64_context->records[k]).flags &
                (RecordEffectWritesFlags | RecordEffectBarrier |
                 RecordEffectCall)) {
                flags = false;
                break;
            }
    }
    if (flags) {
        cc = e->x64_context->records[context->setcc_record].condition;
        if (context->uses[value] == reads &&
            context->allocation->slot[value] == vir::BLOCK_NONE &&
            (reads == 1 || !setcc_is_read(context))) {
            x64::vir_setcc_take_back(context, value);
        }
    } else {
        int size = x64_vir_type_size(context->function->insns[value].type);

        if (!codegen::x64_vir_flags_are_of_result(context, b, value, reg, size,
                                                  0, &cc))
            x64_record_emit_three_registers(e, X64OpTest, size, X64RegisterNone,
                                            reg, reg);
    }
    return cc;
}
} // namespace codegen

} // extern "C++"
