/*
 * The verifier (SPEC-vir.md 12): every rule S1-S5, T1-T6, C1-C7, D1, A1-A4,
 * F1-F2, M1, N1, each failure reported with its rule id, the function, the
 * block and the instruction as `@f bN.I: RULE: message` (I: the index in
 * the block).
 *
 * Phase 1 needs no graph (structure, types, flags, signatures); it stops
 * there when the blocks do not tile the function or a reference is out of
 * range, since the graph rules read them.  Phase 2 builds the graph and the
 * dominators and checks C, D and N.
 */
#include <bit>
#include <array>
#include "common/bytes.h"
#include "common/attributes.h"
#include "common/literal.h"
#include "vir-internal.h"
#include "common/span.h"
#include "common/checked-arithmetic.h"
#include "vir/byte-shuffle.h"

namespace vir
{

struct VerifyState {
    vir::Function *function;
    const vir::Unit *unit;
    common::Buffer *output;
    uint32_t error_maximum, error_count;
    uint32_t
        *value_blocks; /* value -> its block (vir::BLOCK_NONE: a constant) */
    bool is_stopped;   /* phase 1 found what makes the graph unusable */
    bool has_suspends; /* it is before coroutine_split() */
};

static void verify_fail(vir::VerifyState *v, const char *rule, uint32_t blk,
                        uint32_t ins, const char *fmt, ...) VFORMAT(5, 6);
static void verify_fail(vir::VerifyState *v, const char *rule, uint32_t blk,
                        uint32_t ins, const char *fmt, ...)
{
    va_list ap{};
    std::array<char, 300> t;

    if (v->error_count++ >= v->error_maximum || !v->output)
        return;
    common::buffer_format_append(v->output, "@%s",
                                 vir::function_name(v->unit, v->function));
    if (blk != vir::BLOCK_NONE && ins != vir::BLOCK_NONE)
        common::buffer_format_append(v->output, " b%u.%u", blk, ins);
    else if (blk != vir::BLOCK_NONE)
        common::buffer_format_append(v->output, " b%u", blk);
    common::buffer_format_append(v->output, ": %s: ", rule);
    va_start(ap, fmt);
    vsnprintf(t.data(), sizeof(t), fmt, ap);
    va_end(ap);
    common::buffer_string_append(v->output, t.data());
    common::buffer_string_append(v->output, "\n");
}

const char *function_name(const vir::Unit *u, const vir::Function *f)
{
    if (u && f->symbol < u->symbols.size()) {
        return u->symbols[f->symbol].name;
    }
    return "?";
}

static const char *verify_type_name(vir::Type ty)
{
    return vir::type_name_or_unknown(ty);
}
static const char *verify_opcode_name(const vir::Insn *in)
{
    if (vir::opcode_info(in->op).name) {
        return vir::opcode_info(in->op).name;
    }
    return "?";
}

static bool verify_type_is_value(vir::Type ty)
{
    return (ty >= vir::Type::I32 && ty <= vir::Type::Ptr) ||
           vir::type_is_vector(ty) || ty == vir::Type::Externref;
}

bool operand_type_fits(uint32_t k, vir::Type ty, vir::Type rty)
{
    switch (k) {
    case vir::VirOperandKindT:
        return ty == rty;
    case vir::VirOperandKindI:
        return ty == vir::Type::I32 || ty == vir::Type::I64;
    case vir::VirOperandKindI32:
        return ty == vir::Type::I32;
    case vir::VirOperandKindI64:
    case vir::VirOperandKindConstv:
        return ty == vir::Type::I64;
    case vir::VirOperandKindPtr:
        return ty == vir::Type::Ptr;
    case vir::VirOperandKindF32:
        return ty == vir::Type::F32;
    case vir::VirOperandKindF64:
        return ty == vir::Type::F64;
    case vir::VirOperandKindF:
        return ty == vir::Type::F32 || ty == vir::Type::F64;
    case vir::VirOperandKindAny:
        return vir::verify_type_is_value(ty);
    case vir::VirOperandKindX:
        return ty == vir::Type::I32 || ty == vir::Type::I64 ||
               ty == vir::Type::Ptr;
    case vir::VirOperandKindFp:
        return ty == vir::Type::F32 || ty == vir::Type::F64;
    case vir::VirOperandKindVi:
        return vir::type_is_vector(rty) && ty == vir::type_vector_integer(rty);
    case vir::VirOperandKindI16x8:
        return ty == vir::Type::I16x8;
    case vir::VirOperandKindVf:
        return vir::type_is_vector(rty) && ty == vir::type_vector_float(rty);
    case vir::VirOperandKindVlanes:
        /* (i16x8's element type is the i32 that vsplat takes: no lane of it is a scalar) */
        return vir::type_is_vector(ty) && vir::type_element(ty) == rty &&
               vir::type_lane_size(ty) == vir::type_size(rty);
    case vir::VirOperandKindVnarrow:
        return vir::type_is_vector(ty) &&
               2 * vir::type_size(ty) == vir::type_size(rty);
    case vir::VirOperandKindVwide:
        return vir::type_is_vector(ty) &&
               vir::type_size(ty) == 2 * vir::type_size(rty);
    case vir::VirOperandKindVred:
        return vir::type_is_vector(ty) && vir::type_element(ty) == rty &&
               vir::type_lane_size(ty) == vir::type_size(rty) &&
               ty == vir::type_vector_integer(ty);
    case vir::VirOperandKindElem:
        return vir::type_is_vector(rty) && ty == vir::type_element(rty);
    case vir::VirOperandKindMulti:
        return ty == vir::Type::Multi;
    case vir::VirOperandKindBitc:
        if (vir::type_is_vector(rty)) /* (any vector's 128 bits as another) */
            return vir::type_is_vector(ty);
        return (rty == vir::Type::I32 && ty == vir::Type::F32) ||
               (rty == vir::Type::F32 && ty == vir::Type::I32) ||
               (rty == vir::Type::I64 && ty == vir::Type::F64) ||
               (rty == vir::Type::F64 && ty == vir::Type::I64);
    }
    return false;
}

/* ---------------- signatures ---------------- */

/* are the words of a signature at off well formed? (reports nothing) */
static const char *verify_signature_check(const vir::Function *f, uint32_t off)
{
    uint32_t ng = 0;

    if (off == 0 || off >= f->extra_count)
        return "the signature offset is out of range";
    ng = vir::signature_group_count(f->extra[off]);
    if (static_cast<uint64_t>(off) + 3 + 2 * static_cast<uint64_t>(ng) >
        f->extra_count)
        return "the signature is cut off";
    for (uint32_t g = 0; g <= ng; g++) {
        uint32_t w0 = f->extra[off + 1 + 2 * g], w1 = f->extra[off + 2 + 2 * g],
                 k = vir::group_kind(w0), n = vir::group_piece_count(w0);

        if (k == vir::VirGroupReg) {
            /* (none: an empty record of size 0) */
            if (n > 8 || (n < 1 && vir::group_size(w1)))
                return "a register group has 1 to 8 pieces";
            for (uint32_t i = 0; i < 4; i++)
                if ((i < n) != (vir::group_class(w0, i) != vir::VirClassNone) ||
                    vir::group_class(w0, i) > vir::VirClassExternref)
                    return "the piece classes do not match the piece count";
            if ((vir::group_flags(w0) & vir::GROUP_SECOND_WORD) && n != 1)
                return "a second word is one piece";
            if ((vir::group_flags(w0) & vir::GROUP_SIMD) &&
                (n != 1 || vir::group_class(w0, 0) != vir::VirClassV128))
                return "a simd group is one v128 piece";
        } else if (k == vir::VirGroupMem) {
            if (n || vir::group_size(w1) == 0)
                return "a memory group has a size and no pieces";
        } else if (k != vir::VirGroupNone && k != vir::VirGroupSret) {
            return "unknown group kind";
        }
        if ((vir::group_flags(w0) & vir::GROUP_SCALABLE) &&
            k != vir::VirGroupReg &&
            vir::group_size(w1) != vir::SCALABLE_VECTOR_BYTES &&
            vir::group_size(w1) != vir::SCALABLE_PREDICATE_BYTES)
            return "a scalable group is a vector or a predicate";
        if (k == vir::VirGroupSret && g > 0)
            return "sret is only the result group";
        if (g == 0 && k == vir::VirGroupMem)
            return "a result is not a memory group";
    }
    return nullptr;
}

/* the value type of a piece of a class; integer: what an integer one is */
/* a word a group wants in a full integer register: i64 or ptr (not a type) */
constexpr vir::Type verify_full_register = static_cast<vir::Type>(0xfe);

static vir::Type verify_class_type(uint32_t cl, vir::Type integer)
{
    switch (cl) {
    case vir::VirClassF32:
        return vir::Type::F32;
    case vir::VirClassF64:
        return vir::Type::F64;
    case vir::VirClassV128:
        return vir::Type::I64x2;
    case vir::VirClassV256:
        return vir::Type::I64x4;
    case vir::VirClassV512:
        return vir::Type::I64x8;
    case vir::VirClassExternref:
        return vir::Type::Externref;
    default:
        return integer;
    }
}

/* the value types a group's words must have, in order: appends to ty[]; returns the count */
static uint32_t verify_group_types(uint32_t w0, vir::Type *ty, bool sret_first)
{
    uint32_t n = 0;

    switch (vir::group_kind(w0)) {
    case vir::VirGroupReg:
        for (uint32_t i = 0; i < vir::group_piece_count(w0); i++)
            ty[n++] = verify_class_type(vir::group_class(w0, i),
                                        verify_full_register);
        break;
    case vir::VirGroupMem:
        ty[n++] = vir::Type::Ptr;
        break;
    case vir::VirGroupSret:
        if (sret_first)
            ty[n++] = vir::Type::Ptr;
        break;
    }
    return n;
}

/* does a value of type ty fit a piece of class cl? */
static bool verify_piece_type_is_ok(uint32_t cl, vir::Type ty)
{
    if (cl == vir::VirClassInt)
        return ty == vir::Type::I64 || ty == vir::Type::Ptr;
    return ty == verify_class_type(cl, vir::Type::Void);
}

/* verify_full_register: i64 or ptr */
static const char *verify_want_name(vir::Type want)
{
    if (want == verify_full_register)
        return "i64 or ptr";
    return vir::verify_type_name(want);
}

static bool verify_word_type_is_ok(vir::Type want, vir::Type have)
{
    if (want == verify_full_register) {
        return have == vir::Type::I64 || have == vir::Type::Ptr;
    }
    return want == have;
}

/* ---------------- exposure (6.4) ---------------- */

/* Backward exposure edges: a derived value -> each pointer it depends on.
 * A single traversal classifies every slot, including cycles and backedges. */
struct VerifyExposureEdge {
    uint32_t source, next;
};
struct VerifyExposureGraph {
    void *memory_values;
    uint32_t *head, *queue;
    vir::VerifyExposureEdge *edge;
    uint8_t *slots;
};
/* Classify an operand use exactly as the exposure contract in 6.4. For a
 * propagation, out is the derived value; for a branch it is its parameter. */
int verify_exposure_use(vir::Function *f, const vir::Insn *x, uint32_t ins,
                        uint32_t pos, uint32_t *out)
{
    switch (x->op) {
    case vir::Op::Load:
    case vir::Op::Aload:
    case vir::Op::Astore:
    case vir::Op::Axchg:
    case vir::Op::Axadd:
    case vir::Op::Acas:
    case vir::Op::VaStart:
    case vir::Op::VaArg:
    case vir::Op::Memset: {
        if (pos == 0) {
            return vir::VirVerifyExposureSafe;
        }
        return vir::VirVerifyExposureSink;
    }
    case vir::Op::Store: {
        if (pos == 1) {
            return vir::VirVerifyExposureSink;
        }
        return vir::VirVerifyExposureSafe;
    }
    case vir::Op::Memcpy:
    case vir::Op::Psub:
    case vir::Op::Icmp: {
        if (pos > 1) {
            return vir::VirVerifyExposureSink;
        }
        return vir::VirVerifyExposureSafe;
    }
    case vir::Op::Ptradd:
        if (pos != 0)
            return vir::VirVerifyExposureSafe;
        *out = ins;
        return vir::VirVerifyExposureFlow;
    case vir::Op::Select:
        if (pos == 0)
            return vir::VirVerifyExposureSink;
        *out = ins;
        return vir::VirVerifyExposureFlow;
    case vir::Op::Br:
        if (x->a >= f->block_count || pos >= f->blocks[x->a].parameter_count)
            return vir::VirVerifyExposureSafe;
        *out = f->blocks[x->a].first + pos;
        if (*out < f->insn_count) {
            return vir::VirVerifyExposureFlow;
        }
        return vir::VirVerifyExposureSafe;

    default:
        return vir::VirVerifyExposureSink;
    }
}

static void verify_exposure_enqueue(uint8_t *mark, uint32_t *queue,
                                    uint32_t *tail, uint32_t v)
{
    if (!mark[v]) {
        mark[v] = 1;
        queue[(*tail)++] = v;
    }
}

/* Build the propagation edges in two passes so one checked allocation holds
 * all scratch. Allocation or representation failure rejects verification;
 * it can never turn an unknown exposure into an accepted claim. */
static bool verify_exposure_build(vir::Function *f, uint8_t *mark,
                                  vir::VerifyExposureGraph *g)
{
    size_t nedges = 0, heads = 0, edges = 0, total = 0;
    uint32_t at = 0, first = 0, last = 0;

    memset(g, 0, sizeof(*g));
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn x = f->insns[i];
        uint32_t *p = nullptr, out = 0;

        if (vir::opcode_is_constant(x.op))
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &x, false);
        while ((p = vir::operand_iterator_next(&it))) {
            uint32_t pos = 0;
            if (x.op == vir::Op::Br) {
                pos = static_cast<uint32_t>(p - &f->extra[x.c]);
            } else {
                pos = it.pos;
            }
            if (*p < f->insn_count &&
                vir::verify_exposure_use(f, &x, i, pos, &out) ==
                    vir::VirVerifyExposureFlow &&
                ++nedges >= UINT32_MAX)
                return false;
        }
    }
    if (!common::checked_multiply(static_cast<size_t>(f->insn_count),
                                  sizeof(*g->head), &heads) ||
        !common::checked_multiply(nedges, sizeof(*g->edge), &edges) ||
        !common::checked_add(heads, heads, &total) ||
        !common::checked_add(total, edges, &total) ||
        !common::checked_add(total, static_cast<size_t>(f->slot_count), &total))
        return false;
    g->memory_values = malloc(total);
    if (!g->memory_values)
        return false;
    g->head = static_cast<uint32_t *>(g->memory_values);
    g->queue = g->head + f->insn_count;
    g->edge =
        common::object_at<vir::VerifyExposureEdge>(g->queue + f->insn_count);
    g->slots = common::object_at<uint8_t>(g->edge + nedges);
    memset(g->head, 0xff, heads);
    memset(g->slots, 0, f->slot_count);
    memset(mark, 0, f->insn_count);
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn x = f->insns[i];
        uint32_t *p = nullptr, out = 0;

        if (vir::opcode_is_constant(x.op))
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &x, false);
        while ((p = vir::operand_iterator_next(&it))) {
            uint32_t v = *p,
                     pos = x.op == vir::Op::Br
                               ? static_cast<uint32_t>(p - &f->extra[x.c])
                               : it.pos;
            int kind = 0;

            if (v >= f->insn_count)
                continue;
            kind = vir::verify_exposure_use(f, &x, i, pos, &out);
            if (kind == vir::VirVerifyExposureSink)
                vir::verify_exposure_enqueue(mark, g->queue, &last, v);
            else if (kind == vir::VirVerifyExposureFlow) {
                g->edge[at] =
                    VCC_LITERAL(vir::VerifyExposureEdge, v, g->head[out]);
                g->head[out] = at++;
            }
        }
    }
    while (first < last) {
        uint32_t v = g->queue[first++];

        for (uint32_t i = g->head[v]; i != UINT32_MAX; i = g->edge[i].next)
            vir::verify_exposure_enqueue(mark, g->queue, &last,
                                         g->edge[i].source);
    }
    for (uint32_t i = 1; i < f->constant_count; i++)
        if (mark[i] && f->insns[i].op == vir::Op::Slotaddr &&
            f->insns[i].a < f->slot_count)
            g->slots[f->insns[i].a] = 1;
    return true;
}

/* ---------------- phase 1: per instruction ---------------- */

/* the words of the list of in that hold values, with a bounds check: reports T2 once */
static bool verify_lists_in_range_check(vir::VerifyState *v, uint32_t b,
                                        uint32_t i, const vir::Insn *in)
{
    vir::Function *f = v->function;
    vir::Op op = in->op;
    uint32_t ne = f->extra_count;
    bool vir_alloc_check_failure_add = false;

    switch (op) {
    case vir::Op::Call:
    case vir::Op::Ret:
        vir_alloc_check_failure_add =
            in->c == 0 || in->c >= ne ||
            static_cast<uint64_t>(in->c) + 1 + f->extra[in->c] > ne;
        break;
    case vir::Op::Br: {
        uint32_t np = 0;
        if (in->a < f->block_count) {
            np = f->blocks[in->a].parameter_count;
        } else {
            np = 0;
        }

        vir_alloc_check_failure_add =
            np && (in->c == 0 || static_cast<uint64_t>(in->c) + np > ne);
        break;
    }
    case vir::Op::Switch: {
        vir::Type ty = vir::Type::Void;
        if (in->a < f->insn_count)
            ty = f->insns[in->a].type;
        uint32_t st = vir::switch_stride(ty);

        vir_alloc_check_failure_add =
            in->c == 0 || in->c >= ne ||
            static_cast<uint64_t>(in->c) + 1 +
                    static_cast<uint64_t>(f->extra[in->c]) * st >
                ne;
        break;
    }
    case vir::Op::Ibr:
        vir_alloc_check_failure_add =
            in->c == 0 || in->c >= ne ||
            static_cast<uint64_t>(in->c) + 1 + f->extra[in->c] > ne;
        break;
    case vir::Op::Invoke: /* the values, then the normal and the unwind block */
        vir_alloc_check_failure_add =
            in->c == 0 || in->c >= ne ||
            static_cast<uint64_t>(in->c) + 3 + f->extra[in->c] > ne;
        break;
    case vir::Op::Vshuffle: /* the choices */
        vir_alloc_check_failure_add = in->c == 0 || uint64_t{in->c} + 4 > ne;
        for (uint32_t k = 0; !vir_alloc_check_failure_add && k < 16; k++)
            vir_alloc_check_failure_add =
                (f->extra[in->c + k / 4] >> (k % 4 * 8) & 0xff) >
                vir::BYTE_SHUFFLE_ZERO;
        break;
    case vir::Op::Vconst: /* the vector's words */
        vir_alloc_check_failure_add =
            in->a == 0 || uint64_t{in->a} + vir::type_size(in->type) / 4 > ne;
        break;
    case vir::Op::Data: /* the number of words, the words */
        vir_alloc_check_failure_add =
            in->a == 0 || in->a >= ne || !f->extra[in->a] ||
            f->extra[in->a] > vir::DATA_WORDS_MAX ||
            uint64_t{in->a} + 1 + f->extra[in->a] > ne;
        break;
    case vir::Op::Landingpad: /* flags, the clause count, the clauses */
        vir_alloc_check_failure_add =
            in->a == 0 || static_cast<uint64_t>(in->a) + 2 > ne ||
            static_cast<uint64_t>(in->a) + 2 + f->extra[in->a + 1] > ne;
        break;
    case vir::Op::Asm:
    case vir::Op::Asmgoto:
        vir_alloc_check_failure_add =
            in->b == 0 || static_cast<uint64_t>(in->b) + 2 > ne ||
            static_cast<uint64_t>(in->b) + 2 + f->extra[in->b] +
                    2 * static_cast<uint64_t>(f->extra[in->b + 1]) >
                ne;
        if (!vir_alloc_check_failure_add && op == vir::Op::Asmgoto)
            vir_alloc_check_failure_add =
                in->c == 0 || in->c >= ne ||
                static_cast<uint64_t>(in->c) + 2 + f->extra[in->c] > ne;
        break;
    case vir::Op::VaArg:
        vir_alloc_check_failure_add =
            in->b == 0 || static_cast<uint64_t>(in->b) + 2 > ne;
        break;
    default:
        break;
    }
    if (vir_alloc_check_failure_add) {
        vir::verify_fail(v, "T2", b, i, "%s: an operand list is out of range",
                         vir::verify_opcode_name(in));
        v->is_stopped = true;
    }
    return !vir_alloc_check_failure_add;
}

static void verify_insn_check(vir::VerifyState *v, uint32_t b, uint32_t i,
                              uint32_t idx)
{
    vir::Function *f = v->function;
    vir::Insn *in = &f->insns[idx];
    const vir::OpcodeInfo *oi = &vir::opcode_info(in->op);
    vir::Op op = in->op;
    std::array<vir::Type, 3> opty = {vir::Type::Void, vir::Type::Void,
                                     vir::Type::Void};

    /* T1 */
    if (op >= vir::Op::TargetFirst) {
        vir::verify_fail(v, "T1", b, i,
                         "opcode %u is reserved for target instructions",
                         static_cast<unsigned>(op));
        return;
    }
    if (!oi->name) {
        vir::verify_fail(v, "T1", b, i, "%u is not an opcode",
                         static_cast<unsigned>(op));
        return;
    }
    if (!vir::type_is_valid(in->type) ||
        !(oi->type_mask & vir::type_bit(in->type))) {
        vir::verify_fail(v, "T1", b, i, "%s cannot have result type %s",
                         oi->name, vir::verify_type_name(in->type));
        return;
    }
    if (!vir::verify_lists_in_range_check(v, b, i, in))
        return;
    /* T2: value operands exist and have the type the table requires */
    for (uint32_t k = 0; k < 3; k++) {
        uint32_t kd = oi->operand_kinds[k], val = k == 0   ? in->a
                                                  : k == 1 ? in->b
                                                           : in->c;

        if (kd == vir::VirOperandKindNone) {
            if (val) {
                vir::verify_fail(v, "T2", b, i, "%s: operand %c must be 0",
                                 oi->name, static_cast<int>('a' + k));
                return;
            }
            continue;
        }
        if (!vir::operand_kind_is_value(kd))
            continue;
        if (val == 0 || val >= f->insn_count ||
            (!vir::verify_type_is_value(f->insns[val].type) &&
             f->insns[val].type != vir::Type::Multi)) {
            vir::verify_fail(v, "T2", b, i, "%s: operand %c is not a value",
                             oi->name, static_cast<int>('a' + k));
            return;
        }
        opty[k] = f->insns[val].type;
        if (!vir::operand_type_fits(kd, opty[k], in->type)) {
            vir::verify_fail(v, "T2", b, i, "%s: operand %c has type %s",
                             oi->name, static_cast<int>('a' + k),
                             vir::verify_type_name(opty[k]));
            return;
        }
    }
    if ((op == vir::Op::Icmp || op == vir::Op::Fcmp) && opty[0] != opty[1]) {
        vir::verify_fail(v, "T2", b, i,
                         "%s: the operands have different types (%s, %s)",
                         oi->name, vir::verify_type_name(opty[0]),
                         vir::verify_type_name(opty[1]));
        return;
    }
    /* the list operands exist and are values (their types: A1, A2, C3, A4) */
    {
        vir::Insn x = *in;
        uint32_t *p = nullptr;

        vir::OperandIterator it = vir::operand_iterator(f, &x, false);
        while ((p = vir::operand_iterator_next(&it)))
            if (it.pos == 3 &&
                (*p == 0 || *p >= f->insn_count ||
                 !vir::verify_type_is_value(f->insns[*p].type))) {
                vir::verify_fail(v, "T2", b, i,
                                 "%s: an operand in a list is not a value",
                                 oi->name);
                return;
            }
    }
    if ((op == vir::Op::Vinsert &&
         in->c >= (in->type == vir::Type::I32x4 || in->type == vir::Type::F32x4
                       ? 4u
                       : 2u)) ||
        (op == vir::Op::Vextract &&
         in->b >= (in->type == vir::Type::I32 || in->type == vir::Type::F32
                       ? 4u
                       : 2u)) ||
        (op == vir::Op::Vhalf && in->b > 1)) {
        vir::verify_fail(v, "T2", b, i, "%s: lane index out of range",
                         oi->name);
        return;
    }
    /* T3: flags */
    if (in->flags & ~oi->flags_mask) {
        vir::verify_fail(v, "T3", b, i, "%s: flag bits 0x%x are not allowed",
                         oi->name,
                         static_cast<unsigned>(in->flags & ~oi->flags_mask));
        return;
    }
    if (op == vir::Op::Vicmp && (in->flags & 15) > 9) {
        vir::verify_fail(v, "T3", b, i,
                         "vicmp: condition code %u is not allowed",
                         static_cast<unsigned>(in->flags & 15));
        return;
    }
    if (op == vir::Op::Vfcmp && (in->flags & 15) > 7) {
        vir::verify_fail(v, "T3", b, i,
                         "vfcmp: condition code %u is not allowed",
                         static_cast<unsigned>(in->flags & 15));
        return;
    }
    if (op == vir::Op::Icmp &&
        ((in->flags & 15) > 9 ||
         (opty[0] == vir::Type::Ptr && (in->flags & 15) >= 2 &&
          (in->flags & 15) <= 5))) {
        const char *selected = nullptr;
        if (opty[0] == vir::Type::Ptr) {
            selected = " on ptr";
        } else {
            selected = "";
        }
        vir::verify_fail(v, "T3", b, i,
                         "icmp: condition code %u is not allowed%s",
                         static_cast<unsigned>(in->flags & 15), selected);
        return;
    }
    if (op == vir::Op::Fcmp && in->flags & vir::VirInsnFlagSignals &&
        ((in->flags & 15) < 2 || (in->flags & 15) > 5)) {
        vir::verify_fail(v, "T3", b, i,
                         "fcmp: only olt, ole, ogt and oge signal");
        return;
    }
    if (op == vir::Op::Fcmp && (in->flags & 15) > 7) {
        vir::verify_fail(v, "T3", b, i,
                         "fcmp: condition code %u is not allowed",
                         static_cast<unsigned>(in->flags & 15));
        return;
    }
    if ((op == vir::Op::Shl || op == vir::Op::Lshr || op == vir::Op::Ashr) &&
        vir::type_is_vector(in->type) &&
        f->insns[in->b].op != vir::Op::Iconst) {
        vir::verify_fail(v, "T2", b, i,
                         "%s: the count of a vector's shift is not a constant",
                         oi->name);
        return;
    }
    /* T4: widths */
    {
        uint32_t w = 1u << vir::insn_width_log2(in->flags);
        vir::Type vt = vir::Type::Void;
        bool vir_alloc_checker = false;

        if (op == vir::Op::Load || op == vir::Op::Aload ||
            op == vir::Op::Axchg || op == vir::Op::Axadd || op == vir::Op::Acas)
            vt = in->type, vir_alloc_checker = true;
        else if (op == vir::Op::Store || op == vir::Op::Astore)
            vt = opty[1], vir_alloc_checker = true;
        else if (op == vir::Op::Ext)
            vt = opty[0], vir_alloc_checker = true;
        if (vir_alloc_checker) {
            uint32_t sz =
                vir::type_lane_size(vt); /* (a vector's width is its lanes') */
            /* (wasm32: a pointer in memory is four bytes) */
            if (vt == vir::Type::Ptr && f->target == vir::Target::Wasm32)
                sz = 4;
            bool fp = vt == vir::Type::F32 || vt == vir::Type::F64 ||
                      vt == vir::Type::Ptr || vir::type_is_vector(vt);

            if ((fp && w != sz) || (!fp && w > sz)) {
                vir::verify_fail(v, "T4", b, i, "%s: width %u does not fit %s",
                                 oi->name, w, vir::verify_type_name(vt));
                return;
            }
            if (op == vir::Op::Load && (in->flags & vir::VirInsnFlagMs) &&
                (vt == vir::Type::F32 || vt == vir::Type::F64 ||
                 vt == vir::Type::Ptr || vir::type_is_vector(vt))) {
                vir::verify_fail(v, "T4", b, i, "load: sign extension of %s",
                                 vir::verify_type_name(vt));
                return;
            }
        }
    }
    /* M2: an alias tag (SPEC 7.2) is on a plain scalar access */
    if ((op == vir::Op::Load || op == vir::Op::Store) &&
        vir::access_tag(in) != 0) {
        vir::Type vt = opty[1];

        if (op == vir::Op::Load)
            vt = in->type;
        if (in->flags & vir::VirInsnFlagVol) {
            vir::verify_fail(v, "M2", b, i, "%s: a volatile access has no tag",
                             oi->name);
            return;
        }
        if (vir::type_is_vector(vt)) {
            vir::verify_fail(v, "M2", b, i, "%s: a vector access has no tag",
                             oi->name);
            return;
        }
    }
    /* M3: the zero bits of a load (SPEC 7.2) are some of those of a whole number, and the bits it is of fewer than are
       loaded */
    const vir::LoadFacts said = vir::load_facts(in->c);
    if (op == vir::Op::Load && in->c &&
        ((in->flags & vir::VirInsnFlagVol) ||
         (in->type != vir::Type::I32 && in->type != vir::Type::I64 &&
          in->type != vir::Type::Ptr) ||
         said.zeros >= 8 * vir::type_size(in->type) ||
         (said.bits &&
          (said.zeros >= said.bits || (in->flags & vir::VirInsnFlagMs) ||
           said.bits >= 8u << vir::insn_width_log2(in->flags))))) {
        if (said.bits)
            vir::verify_fail(v, "M3", b, i, "load: %u zero bits, %u bits of %s",
                             said.zeros, said.bits,
                             vir::verify_type_name(in->type));
        else
            vir::verify_fail(v, "M3", b, i, "load: %u zero bits of %s",
                             said.zeros, vir::verify_type_name(in->type));
        return;
    }
    /* T5 */
    if (op == vir::Op::Memcpy || op == vir::Op::Memset) {
        if (f->insns[in->c].op != vir::Op::Iconst) {
            vir::verify_fail(v, "T5", b, i, "%s: the size is not a constant",
                             oi->name);
            return;
        }
    }
    /* T6 */
    if (op == vir::Op::Carry) {
        const vir::Op of = f->insns[in->a].op;

        if (in->a + 1 != f->blocks[b].first + i ||
            (of != vir::Op::Add && of != vir::Op::Sub && of != vir::Op::Addc &&
             of != vir::Op::Subb)) {
            vir::verify_fail(v, "T6", b, i,
                             "carry: not right behind the add, sub, addc or "
                             "subb it reads");
            return;
        }
    }
    if ((op == vir::Op::Addc || op == vir::Op::Subb) &&
        opty[2] != vir::Type::I32) {
        vir::verify_fail(v, "T2", b, i, "%s: the carry is no i32", oi->name);
        return;
    }
    if (op == vir::Op::Proj) {
        const vir::Insn *pr = &f->insns[in->a];
        uint32_t n = 0;
        std::array<vir::Type, 8> pt;

        if (pr->op == vir::Op::Landingpad) {
            /* the exception's address, then the selector (8.8) */
            static std::array<const vir::Type, 2> lpad_types = {vir::Type::Ptr,
                                                                vir::Type::I32};

            if (in->b >= 2) {
                vir::verify_fail(v, "T6", b, i,
                                 "proj: index %u, a landingpad has 2 pieces",
                                 in->b);
                return;
            }
            if (in->type != lpad_types[in->b]) {
                vir::verify_fail(v, "T6", b, i, "proj: the piece is %s, not %s",
                                 vir::verify_type_name(lpad_types[in->b]),
                                 vir::verify_type_name(in->type));
                return;
            }
        } else if (pr->op == vir::Op::Umulwide) {
            if (in->b >= 2 || in->type != vir::Type::I64) {
                vir::verify_fail(
                    v, "T6", b, i,
                    "proj: a umulwide has 2 pieces of i64, no piece %u of %s",
                    in->b, vir::verify_type_name(in->type));
                return;
            }
        } else if (pr->op == vir::Op::Call || pr->op == vir::Op::Invoke) {
            uint32_t off = pr->b;
            const char *e = vir::verify_signature_check(f, off);

            if (e) {
                vir::verify_fail(v, "T6", b, i,
                                 "proj: the producer's signature is bad");
                return;
            }
            n = vir::verify_group_types(f->extra[off + 1], pt.data(), false);
            if (in->b >= n) {
                vir::verify_fail(v, "T6", b, i,
                                 "proj: index %u, the result has %u pieces",
                                 in->b, n);
                return;
            }
            if (!vir::verify_word_type_is_ok(pt[in->b], in->type)) {
                vir::verify_fail(v, "T6", b, i, "proj: the piece is %s, not %s",
                                 vir::verify_want_name(pt[in->b]),
                                 vir::verify_type_name(in->type));
                return;
            }
        } else if ((pr->op == vir::Op::Asm || pr->op == vir::Op::Asmgoto) &&
                   pr->b < f->extra_count) {
            uint32_t no = f->extra[pr->b];

            if (in->b >= no) {
                vir::verify_fail(v, "T6", b, i,
                                 "proj: index %u, the result has %u pieces",
                                 in->b, no);
                return;
            }
        } else {
            vir::verify_fail(
                v, "T6", b, i,
                "proj: the producer is %s, not a call, asm or landingpad",
                vir::verify_opcode_name(pr));
            return;
        }
    }
}

/* ---------------- phase 2 ---------------- */

static bool verify_asm_constraint_is_memory(const char *c)
{
    for (; *c; c++)
        if (*c == 'm' || *c == 'o' || *c == 'V' || *c == 'Q')
            return true;
    return false;
}

static void verify_asm_check(vir::VerifyState *v, uint32_t b, uint32_t i,
                             const vir::Insn *in)
{
    vir::Function *f = v->function;
    const vir::UnitAsm *a = nullptr;
    uint32_t no = f->extra[in->b], ni = f->extra[in->b + 1], memout = 0,
             regout = 0, nops = 0;

    if (!v->unit)
        return;
    if (in->a >= v->unit->asms.size()) {
        vir::verify_fail(v, "A4", b, i, "asm template !%u does not exist",
                         in->a);
        return;
    }
    a = &v->unit->asms[in->a];
    nops = a->output_count + a->input_count;
    /* the compiler's form (SPEC-vir.md, the asm instruction; codegen/vir/builder.h): a descriptor also holds a register
       and a kind above its low byte, and in-out, immediate and zero operands are inputs of
       their own, and an alternative of the constraint is already chosen, so only each
       operand's index is checked */
    bool packed = false;
    for (uint32_t k = 0; k < no + ni; k++) {
        uint32_t at = in->b + 2 + k;
        if (k >= no)
            at = in->b + 2 + no + 2 * (k - no);
        if (f->extra[at] > 0xff)
            packed = true;
    }
    for (const auto *output : common::vspan(a->outputs, a->output_count)) {
        if (vir::verify_asm_constraint_is_memory(output)) {
            memout++;
        } else {
            regout++;
        }
    }
    if (!packed && (no != regout || ni != a->input_count + memout)) {
        vir::verify_fail(v, "A4", b, i,
                         "asm !%u has %u register outputs and %u inputs, the "
                         "instruction %u and %u",
                         in->a, regout, a->input_count + memout, no, ni);
        return;
    }
    if (no == 0   ? in->type != vir::Type::Void
        : no == 1 ? !vir::verify_type_is_value(in->type)
                  : in->type != vir::Type::Multi) {
        vir::verify_fail(v, "A4", b, i,
                         "asm with %u outputs has result type %s", no,
                         vir::verify_type_name(in->type));
        return;
    }
    for (uint32_t k = 0; k < ni; k++) {
        uint32_t d = f->extra[in->b + 2 + no + 2 * k],
                 val = f->extra[in->b + 3 + no + 2 * k];
        if (packed)
            d &= 0xff;
        const char *c = nullptr;
        if (d < a->output_count) {
            c = a->outputs[d];
        } else if (d < nops) {
            c = a->inputs[d - a->output_count];
        } else {
            c = nullptr;
        }

        if (!c) {
            vir::verify_fail(v, "A4", b, i,
                             "operand %u does not exist in the template", d);
            return;
        }
        if (!packed && vir::verify_asm_constraint_is_memory(c) &&
            val < f->insn_count && f->insns[val].type != vir::Type::Ptr) {
            vir::verify_fail(
                v, "A4", b, i,
                "memory operand %u has a value of type %s, not ptr", d,
                vir::verify_type_name(f->insns[val].type));
            return;
        }
    }
    if (in->op == vir::Op::Asmgoto) {
        if (f->extra[in->c] != a->labels)
            vir::verify_fail(v, "A4", b, i,
                             "asmgoto lists %u labels, the template has %u",
                             f->extra[in->c], a->labels);
    } else if (a->labels) {
        vir::verify_fail(v, "A4", b, i,
                         "asm !%u has labels: it must be asmgoto", in->a);
    }
}

/* does a call result of type ty fit the result group w0? */
static bool verify_result_type_is_ok(uint32_t w0, vir::Type ty)
{
    uint32_t k = vir::group_kind(w0), np = vir::group_piece_count(w0);

    if (k == vir::VirGroupReg && np == 1)
        return verify_piece_type_is_ok(vir::group_class(w0, 0), ty);
    if (k == vir::VirGroupReg && np) /* (none: an empty record, void) */
        return ty == vir::Type::Multi;
    return ty == vir::Type::Void;
}

static void verify_call_check(vir::VerifyState *v, uint32_t b, uint32_t i,
                              const vir::Insn *in)
{
    vir::Function *f = v->function;
    const char *e = vir::verify_signature_check(f, in->b);
    uint32_t off = in->b, ng = 0, n = 0, expect = 0;
    std::array<vir::Type, 1024> want;

    if (e) {
        vir::verify_fail(v, "A1", b, i, "call: %s", e);
        return;
    }
    ng = vir::signature_group_count(f->extra[off]);
    n = f->extra[in->c];
    if (!vir::verify_result_type_is_ok(f->extra[off + 1], in->type)) {
        vir::verify_fail(
            v, "A1", b, i,
            "call: the result type %s does not fit the result group",
            vir::verify_type_name(in->type));
        return;
    }
    if (vir::group_kind(f->extra[off + 1]) == vir::VirGroupSret) {
        want[expect++] = vir::Type::Ptr;
        if (in->flags &
            (vir::VirInsnFlagCallPure | vir::VirInsnFlagCallConst)) {
            vir::verify_fail(v, "A5", b, i,
                             "call: a pure call writes its result in memory");
            return;
        }
    }
    for (uint32_t g = 0; g < ng; g++) {
        std::array<vir::Type, 8> pt;
        uint32_t m = vir::verify_group_types(f->extra[off + 3 + 2 * g],
                                             pt.data(), false);

        if (expect + m > sizeof(want)) {
            vir::verify_fail(v, "A1", b, i,
                             "call: too many argument words for the checker");
            return;
        }
        for (auto entry : common::vspan(pt.data(), m))
            want[expect++] = entry;
    }
    if (n != expect) {
        vir::verify_fail(
            v, "A1", b, i,
            "call: the signature takes %u words, the call passes %u", expect,
            n);
        return;
    }
    for (uint32_t k = 0; k < n; k++) {
        uint32_t val = f->extra[in->c + 1 + k];

        if (!vir::verify_word_type_is_ok(want[k], f->insns[val].type)) {
            vir::verify_fail(
                v, "A1", b, i,
                "call: argument %u has type %s, the signature wants %s", k,
                vir::verify_type_name(f->insns[val].type),
                vir::verify_want_name(want[k]));
            return;
        }
    }
}

bool insn_check(vir::Function *f, uint32_t idx, common::Buffer *out)
{
    vir::VerifyState v = {.function = f, .output = out, .error_maximum = 1};
    const vir::Insn &in = f->insns[idx];

    vir::verify_insn_check(&v, vir::BLOCK_NONE, vir::BLOCK_NONE, idx);
    if (!v.error_count && (in.op == vir::Op::Call || in.op == vir::Op::Invoke))
        vir::verify_call_check(&v, vir::BLOCK_NONE, vir::BLOCK_NONE, &in);
    return v.error_count == 0;
}

static void verify_return_check(vir::VerifyState *v, uint32_t b, uint32_t i,
                                const vir::Insn *in)
{
    vir::Function *f = v->function;
    uint32_t n = f->extra[in->c], m = 0;
    std::array<vir::Type, 8> pt;

    if (vir::verify_signature_check(f, f->signature)) {
        vir::verify_fail(v, "A2", b, i, "ret: the function's signature is bad");
        return;
    }
    m = vir::verify_group_types(f->extra[f->signature + 1], pt.data(), false);
    if (n != m) {
        vir::verify_fail(
            v, "A2", b, i,
            "ret: the result group has %u pieces, ret returns %u values", m, n);
        return;
    }
    for (uint32_t k = 0; k < n; k++) {
        uint32_t val = f->extra[in->c + 1 + k];

        if (!vir::verify_word_type_is_ok(pt[k], f->insns[val].type)) {
            vir::verify_fail(v, "A2", b, i,
                             "ret: value %u has type %s, the result wants %s",
                             k, vir::verify_type_name(f->insns[val].type),
                             vir::verify_want_name(pt[k]));
            return;
        }
    }
}

static void verify_switch_check(vir::VerifyState *v, uint32_t b, uint32_t i,
                                const vir::Insn *in)
{
    vir::Function *f = v->function;
    uint32_t n = vir::switch_count(f, in);
    uint64_t prev_hi = 0;

    for (uint32_t k = 0; k < n; k++) {
        vir::SwitchCase c = vir::switch_case_get(f, in, k);
        uint64_t lo = c.lo, hi = c.hi;

        if (lo > hi) {
            vir::verify_fail(v, "C5", b, i, "switch: case %u has lo above hi",
                             k);
            return;
        }
        if (k && lo <= prev_hi) {
            vir::verify_fail(v, "C5", b, i,
                             "switch: case %u overlaps or is out of order", k);
            return;
        }
        prev_hi = hi;
    }
}

/* the dominance and use rules for one instruction */
/* an invoke's normal (k 0) or unwind (k 1) block; vir::BLOCK_NONE when its list is out of range */
static uint32_t verify_invoke_target(const vir::Function *f,
                                     const vir::Insn *in, uint32_t k)
{
    if (in->c >= f->extra_count ||
        static_cast<uint64_t>(in->c) + 3 + f->extra[in->c] > f->extra_count)
        return vir::BLOCK_NONE;
    return f->extra[in->c + 1 + f->extra[in->c] + k];
}

/* whether its first parameter is an address */
static bool verify_has_frame(const vir::Function *f)
{
    const vir::Block &start = f->blocks[0];
    for (uint32_t i = start.first; i < start.first + start.insn_count; i++) {
        const vir::Insn &in = f->insns[i];
        if (in.op == vir::Op::Param && !in.a && !in.b)
            return in.type == vir::Type::Ptr;
    }
    return false;
}

/* E1-E4 (8.8): exceptions */
static void verify_exceptions_check(vir::VerifyState *v)
{
    vir::Function *f = v->function;
    bool eh = (f->flags & vir::VirFunctionFlagEh) != 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        bool lpad = (k->flags & vir::VirBlockFlagLpad) != 0, first = true;

        if (lpad && !eh)
            vir::verify_fail(v, "E1", b, vir::BLOCK_NONE,
                             "a landing pad in a function without a "
                             "personality routine");
        /* E3: a landing pad is reached by unwind edges only */
        for (uint32_t j = 0; lpad && j < k->predecessor_count; j++) {
            uint32_t p = f->extra[k->predecessor_first + j],
                     t = vir::block_terminator(f, p);

            if (f->insns[t].op != vir::Op::Invoke ||
                vir::verify_invoke_target(f, &f->insns[t], 1) != b ||
                vir::verify_invoke_target(f, &f->insns[t], 0) == b) {
                vir::verify_fail(v, "E3", b, vir::BLOCK_NONE,
                                 "a landing pad reached from b%u other than "
                                 "by an unwind edge",
                                 p);
                break;
            }
        }
        for (uint32_t i = 0; i < k->insn_count; i++) {
            const vir::Insn *x = &f->insns[k->first + i];
            vir::Op op = x->op;

            if (vir::opcode_is_constant(op))
                continue;
            if (op == vir::Op::Suspend && v->has_suspends &&
                !vir::verify_has_frame(f))
                vir::verify_fail(v, "C8", b, i,
                                 "a suspend without the address of a frame in "
                                 "param 0.0");
            if (op == vir::Op::Suspend && !v->has_suspends)
                vir::verify_fail(v, "C8", b, i,
                                 "a suspend that coroutine_split has not "
                                 "taken away");
            if (!eh && (op == vir::Op::Invoke || op == vir::Op::Landingpad ||
                        op == vir::Op::Resume || op == vir::Op::Unwind ||
                        op == vir::Op::Ehtypeid))
                vir::verify_fail(v, "E1", b, i,
                                 "%s in a function without a personality "
                                 "routine",
                                 vir::verify_opcode_name(x));
            if (op == vir::Op::Landingpad && !(lpad && first))
                vir::verify_fail(v, "E3", b, i,
                                 "landingpad other than as the first "
                                 "instruction of a landing pad");
            if (lpad && first && op != vir::Op::Landingpad)
                vir::verify_fail(v, "E3", b, i,
                                 "a landing pad starts with %s, not landingpad",
                                 vir::verify_opcode_name(x));
            first = false;
            if (op == vir::Op::Invoke) { /* E2 */
                uint32_t normal = vir::verify_invoke_target(f, x, 0),
                         unwind = vir::verify_invoke_target(f, x, 1);

                if (normal >= f->block_count || unwind >= f->block_count)
                    continue;
                if (!(f->blocks[unwind].flags & vir::VirBlockFlagLpad))
                    vir::verify_fail(v, "E2", b, i,
                                     "invoke unwinds to b%u, which is not a "
                                     "landing pad",
                                     unwind);
                if (f->blocks[normal].flags & vir::VirBlockFlagLpad)
                    vir::verify_fail(v, "E2", b, i,
                                     "invoke continues normally in b%u, a "
                                     "landing pad",
                                     normal);
                if (f->blocks[normal].predecessor_count != 1)
                    vir::verify_fail(v, "E2", b, i,
                                     "invoke's normal block b%u has another "
                                     "predecessor",
                                     normal);
            }
            if (op == vir::Op::Ehtypeid) { /* E4: a type some clause catches */
                bool found = false;

                for (uint32_t j = f->constant_count;
                     j < f->insn_count && !found; j++) {
                    const vir::Insn *l = &f->insns[j];

                    if (l->op != vir::Op::Landingpad ||
                        static_cast<uint64_t>(l->a) + 2 > f->extra_count)
                        continue;
                    for (uint32_t c = 0;
                         c < f->extra[l->a + 1] &&
                         static_cast<uint64_t>(l->a) + 2 + c < f->extra_count;
                         c++)
                        if (f->extra[l->a + 2 + c] == x->a + 1)
                            found = true;
                }
                if (!found)
                    vir::verify_fail(
                        v, "E4", b, i,
                        "ehtypeid of a type no landingpad catches");
            }
        }
    }
}

static void verify_uses_check(vir::VerifyState *v, uint32_t b, uint32_t i,
                              uint32_t idx)
{
    vir::Function *f = v->function;
    vir::Insn x = f->insns[idx];
    uint32_t *p = nullptr;

    if (f->blocks[b].immediate_dominator == vir::BLOCK_NONE)
        return;
    vir::OperandIterator it = vir::operand_iterator(f, &x, false);
    while ((p = vir::operand_iterator_next(&it))) {
        uint32_t d = *p, db = 0;

        if (d == 0 || d >= f->insn_count ||
            vir::opcode_is_constant(f->insns[d].op))
            continue;
        db = v->value_blocks[d];
        if (db == vir::BLOCK_NONE ||
            f->blocks[db].immediate_dominator == vir::BLOCK_NONE)
            continue;
        if (f->insns[d].op == vir::Op::Invoke) {
            /* only where the normal block dominates: on the unwind edge there is no result */
            uint32_t normal = vir::verify_invoke_target(f, &f->insns[d], 0);

            if (normal >= f->block_count || !vir::block_dominates(f, normal, b))
                vir::verify_fail(v, "D1", b, i,
                                 "%s uses the result of an invoke where its "
                                 "normal block does not dominate",
                                 vir::verify_opcode_name(&x));
        } else if (
            f->insns[d].op ==
            vir::Op::
                Asmgoto) { /* only blocks the terminator's block strictly dominates */
            if (db == b || !vir::block_dominates(f, db, b))
                vir::verify_fail(v, "D1", b, i,
                                 "%s uses the result of an asmgoto in a block "
                                 "that b%u does not strictly dominate",
                                 vir::verify_opcode_name(&x), db);
        } else if (db == b) {
            if (d >= idx)
                vir::verify_fail(v, "D1", b, i,
                                 "%s uses a value defined later in the block",
                                 vir::verify_opcode_name(&x));
        } else if (!vir::block_dominates(f, db, b)) {
            vir::verify_fail(
                v, "D1", b, i,
                "%s uses a value of b%u, which does not dominate b%u",
                vir::verify_opcode_name(&x), db, b);
        } else {
            continue;
        }
        return;
    }
}

/* G1: debug values (PLAN-debuginfo D5a) are sorted, each before an instruction of a block that
   is not a parameter; G2: a value one names is a block's and comes before it (in its block, or
   in a block that dominates); a constant is a constant */
static void verify_debug_values_check(vir::VerifyState *v)
{
    vir::Function *f = v->function;

    for (uint32_t i = 0; i < f->debug_value_count; i++) {
        const vir::DebugValue &d = f->debug_values[i];
        uint32_t b = 0, db = 0;

        if (i && d.before < f->debug_values[i - 1].before) {
            vir::verify_fail(v, "G1", vir::BLOCK_NONE, vir::BLOCK_NONE,
                             "debug value %u comes before %u's instruction", i,
                             i - 1);
            return;
        }
        if (d.before < f->constant_count || d.before >= f->insn_count ||
            f->insns[d.before].op == vir::Op::Bparam) {
            vir::verify_fail(v, "G1", vir::BLOCK_NONE, vir::BLOCK_NONE,
                             "debug value %u is not before an instruction of "
                             "a block's body",
                             i);
            return;
        }
        b = v->value_blocks[d.before];
        if (!d.value) {
            if ((d.constant.flags & vir::VIR_DEBUG_VALUE_MEMORY) &&
                (d.constant.op != vir::Op::Slotaddr ||
                 d.constant.a >= f->slot_count))
                vir::verify_fail(v, "G2", b, d.before - f->blocks[b].first,
                                 "debug value %u's memory is not a slot", i);
            if (d.constant.op != vir::Op::Nop &&
                !vir::opcode_is_constant(d.constant.op))
                vir::verify_fail(v, "G2", b, d.before - f->blocks[b].first,
                                 "debug value %u holds a %s, not a constant", i,
                                 vir::verify_opcode_name(&d.constant));
            continue;
        }
        if (d.value >= f->insn_count || d.value < f->constant_count ||
            f->insns[d.value].type == vir::Type::Void) {
            vir::verify_fail(v, "G2", b, d.before - f->blocks[b].first,
                             "debug value %u names no value", i);
            continue;
        }
        db = v->value_blocks[d.value];
        bool defined = false;

        if (f->insns[d.value].op == vir::Op::Invoke) {
            /* (as an operand's: on the unwind edge there is no result) */
            uint32_t normal =
                vir::verify_invoke_target(f, &f->insns[d.value], 0);

            defined =
                normal < f->block_count && vir::block_dominates(f, normal, b);
        } else if (db == b) {
            defined = d.value < d.before;
        } else {
            defined = vir::block_dominates(f, db, b);
        }
        if (!defined)
            vir::verify_fail(v, "G2", b, d.before - f->blocks[b].first,
                             "debug value %u's value is not defined before it",
                             i);
    }
}

static void verify_graph_check(vir::VerifyState *v)
{
    vir::Function *f = v->function;
    vir::Context *c = vir::context_get();
    uint32_t *mark =
        c->bs
            [0]; /* a stamp per block (the successors are in sc, so bs[0] is free) */

    /* C1 */
    if (f->blocks[0].parameter_count)
        vir::verify_fail(v, "C1", 0, vir::BLOCK_NONE, "block 0 has parameters");
    if (f->blocks[0].predecessor_count)
        vir::verify_fail(v, "C1", 0, vir::BLOCK_NONE,
                         "block 0 has predecessors");
    for (uint32_t b = 1; b < f->block_count; b++)
        if (f->blocks[b].immediate_dominator == vir::BLOCK_NONE)
            vir::verify_fail(v, "C1", b, vir::BLOCK_NONE,
                             "unreachable from block 0");
    /* C2 */
    for (uint32_t b = 1; b < f->block_count; b++)
        if (f->blocks[b].immediate_dominator != vir::BLOCK_NONE &&
            f->blocks[b].immediate_dominator > b)
            vir::verify_fail(v, "C2", b, vir::BLOCK_NONE,
                             "comes before its immediate dominator b%u",
                             f->blocks[b].immediate_dominator);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = 0; i < k->insn_count; i++) {
            uint32_t idx = k->first + i;
            vir::Insn x = f->insns[idx];
            vir::OperandIterator it{};
            uint32_t *p = nullptr;

            if (!vir::opcode_info(x.op).name || x.op >= vir::Op::TargetFirst)
                continue;
            /* C3 */
            if (x.op == vir::Op::Br && x.a < f->block_count) {
                const vir::Block *t = &f->blocks[x.a];

                for (uint32_t j = 0; j < t->parameter_count; j++) {
                    uint32_t val = f->extra[x.c + j];
                    vir::Type want = f->insns[t->first + j].type;

                    if (f->insns[val].type != want) {
                        vir::verify_fail(
                            v, "C3", b, i,
                            "br b%u: argument %u has type %s, the parameter %s",
                            x.a, j, vir::verify_type_name(f->insns[val].type),
                            vir::verify_type_name(want));
                        break;
                    }
                }
            }
            /* C4, C5, C6, C7 */
            if (x.op == vir::Op::Brif || x.op == vir::Op::Switch ||
                x.op == vir::Op::Ibr || x.op == vir::Op::Asmgoto ||
                x.op == vir::Op::Invoke || x.op == vir::Op::Suspend) {
                it = vir::operand_iterator(f, &x, true);
                while ((p = vir::operand_iterator_next(&it)))
                    if (*p < f->block_count && f->blocks[*p].parameter_count) {
                        vir::verify_fail(v, "C4", b, i,
                                         "%s targets b%u, which has parameters",
                                         vir::verify_opcode_name(&x), *p);
                        break;
                    }
            }
            if (x.op == vir::Op::Switch)
                vir::verify_switch_check(v, b, i, &x);
            if (x.op == vir::Op::Ibr) {
                uint32_t n = f->extra[x.c], vir_alloc_stamp_next = idx + 1;
                bool vir_alloc_check_failure_add = false;

                for (auto &entry : common::vspan(mark, f->block_count))
                    entry = 0;
                for (uint32_t j = 0; j < n && !vir_alloc_check_failure_add;
                     j++) {
                    uint32_t t = f->extra[x.c + 1 + j];

                    mark[t] = vir_alloc_stamp_next;
                    if (!(f->blocks[t].flags & vir::VirBlockFlagAddr)) {
                        vir::verify_fail(v, "C6", b, i,
                                         "ibr lists b%u, which has no VB_ADDR",
                                         t);
                        vir_alloc_check_failure_add = true;
                    }
                }
                for (uint32_t j = 0;
                     j < f->block_count && !vir_alloc_check_failure_add; j++)
                    if ((f->blocks[j].flags & vir::VirBlockFlagAddr) &&
                        mark[j] != vir_alloc_stamp_next) {
                        vir::verify_fail(
                            v, "C6", b, i,
                            "ibr does not list b%u, whose address is taken", j);
                        vir_alloc_check_failure_add = true;
                    }
            }
            if (x.op == vir::Op::Asmgoto) {
                it = vir::operand_iterator(f, &x, true);
                while ((p = vir::operand_iterator_next(&it))) {
                    const vir::Block *t = &f->blocks[*p];
                    bool vir_alloc_check_failure_add = false;

                    for (uint32_t j = 0; j < t->predecessor_count; j++)
                        if (f->extra[t->predecessor_first + j] != b)
                            vir_alloc_check_failure_add = true;
                    if (vir_alloc_check_failure_add || !t->predecessor_count) {
                        vir::verify_fail(
                            v, "C7", b, i,
                            "asmgoto target b%u has another predecessor", *p);
                        break;
                    }
                }
            }
            /* A3, A4, D1 */
            if (x.op == vir::Op::Call &&
                (x.flags & vir::VirInsnFlagCallNoreturn) &&
                (i + 1 >= k->insn_count ||
                 f->insns[idx + 1].op != vir::Op::Trap))
                vir::verify_fail(v, "A3", b, i,
                                 "a noreturn call is not followed by trap");
            if (x.op == vir::Op::Invoke &&
                (x.flags & vir::VirInsnFlagCallNoreturn)) {
                uint32_t normal = vir::verify_invoke_target(f, &x, 0);

                if (normal < f->block_count &&
                    f->insns[vir::block_terminator(f, normal)].op !=
                        vir::Op::Trap)
                    vir::verify_fail(v, "A3", b, i,
                                     "a noreturn invoke's normal block b%u "
                                     "does not end in trap",
                                     normal);
            }
            if (x.op == vir::Op::Call || x.op == vir::Op::Invoke)
                vir::verify_call_check(v, b, i, &x);
            if (x.op == vir::Op::Ret)
                vir::verify_return_check(v, b, i, &x);
            if (x.op == vir::Op::Asm || x.op == vir::Op::Asmgoto)
                vir::verify_asm_check(v, b, i, &x);
            vir::verify_uses_check(v, b, i, idx);
        }
    }
    /* C6 also: a labeladdr must name a VIR_BLOCK_FLAG_ADDR block (S2 reports that) */
    vir::verify_exceptions_check(v);
}

static void verify_misc_check(vir::VerifyState *v)
{
    vir::Function *f = v->function;
    vir::Context *c = vir::context_get();
    auto *mark = common::object_at<uint8_t>(c->auxiliary);

    /* F1 */
    if (f->flags & vir::VirFunctionFlagNofp)
        for (uint32_t b = 0; b < f->block_count; b++)
            for (uint32_t i = 0; i < f->blocks[b].insn_count; i++) {
                const vir::Insn *x = &f->insns[f->blocks[b].first + i];

                if (x->type == vir::Type::F32 || x->type == vir::Type::F64) {
                    vir::verify_fail(v, "F1", b, i,
                                     "%s has type %s in a nofp function",
                                     vir::verify_opcode_name(x),
                                     vir::verify_type_name(x->type));
                    return;
                }
            }
    for (uint32_t i = 1;
         i < f->constant_count && (f->flags & vir::VirFunctionFlagNofp); i++)
        if (f->insns[i].op == vir::Op::Fconst) {
            vir::verify_fail(v, "F1", vir::BLOCK_NONE, vir::BLOCK_NONE,
                             "fconst in a nofp function");
            break;
        }
    /* F2 */
    if (!(f->flags & vir::VirFunctionFlagVariadic))
        for (uint32_t b = 0; b < f->block_count; b++)
            for (uint32_t i = 0; i < f->blocks[b].insn_count; i++)
                if (f->insns[f->blocks[b].first + i].op == vir::Op::VaStart) {
                    vir::verify_fail(
                        v, "F2", b, i,
                        "va_start in a function that is not variadic");
                    return;
                }
    (void)mark;
}

static void verify_slots_check(vir::VerifyState *v)
{
    vir::Function *f = v->function;
    auto *mark = common::object_at<uint8_t>(vir::context_get()->auxiliary);
    vir::VerifyExposureGraph graph = {.memory_values = nullptr};
    bool have_slotaddr = false;

    if ((f->flags & vir::VirFunctionFlagExposure) && f->slot_count)
        for (uint32_t i = 1; i < f->constant_count; i++)
            if (f->insns[i].op == vir::Op::Slotaddr) {
                have_slotaddr = true;
                break;
            }
    if (have_slotaddr && !vir::verify_exposure_build(f, mark, &graph)) {
        vir::verify_fail(
            v, "M1", vir::BLOCK_NONE, vir::BLOCK_NONE,
            "cannot analyze slot exposure: too many uses or out of memory");
        return;
    }
    for (uint32_t s = 0; s < f->slot_count; s++) {
        const vir::Slot *sl = &f->slot[s];

        if (!std::has_single_bit(sl->align)) {
            vir::verify_fail(v, "M1", vir::BLOCK_NONE, vir::BLOCK_NONE,
                             "slot $%u: the alignment %u is not a power of two",
                             s, sl->align);
            continue;
        }
        if (sl->size >= (static_cast<uint64_t>(1) << 40)) {
            vir::verify_fail(v, "M1", vir::BLOCK_NONE, vir::BLOCK_NONE,
                             "slot $%u: the size %llu is too large", s,
                             static_cast<unsigned long long>(sl->size));
            continue;
        }
        if (f->flags & vir::VirFunctionFlagExposure) {
            bool e = have_slotaddr && graph.slots[s],
                 claim = (sl->flags & vir::VirSlotFlagExposed) != 0;

            if (e != claim)
                vir::verify_fail(
                    v, "M1", vir::BLOCK_NONE, vir::BLOCK_NONE,
                    "slot $%u is %sexposed, the function says %sexposed", s,
                    e ? "" : "not ", claim ? "" : "not ");
        }
    }
    free(graph.memory_values);
}

/* N1: canonical form (2.4) */
static void verify_canonical_check(vir::VerifyState *v)
{
    vir::Function *f = v->function;
    uint32_t nxt = 1;
    bool order_bad = false;

    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = 0; i < f->blocks[b].insn_count; i++) {
            uint32_t idx = f->blocks[b].first + i;
            vir::Insn x = f->insns[idx];
            uint32_t *p = nullptr;

            if (x.op == vir::Op::Nop) {
                vir::verify_fail(v, "N1", b, i, "a nop in the block region");
                return;
            }
            vir::OperandIterator it = vir::operand_iterator(f, &x, false);
            while ((p = vir::operand_iterator_next(&it))) {
                uint32_t d = *p;

                if (d == 0 || d >= f->constant_count)
                    continue;
                if (d == nxt)
                    nxt++;
                else if (d > nxt && !order_bad) {
                    vir::verify_fail(v, "N1", b, i,
                                     "constant %u is used before constant %u: "
                                     "not in order of first use",
                                     d, nxt);
                    order_bad = true;
                }
            }
        }
    if (!order_bad && nxt < f->constant_count)
        vir::verify_fail(v, "N1", vir::BLOCK_NONE, vir::BLOCK_NONE,
                         "%u constants are not used", f->constant_count - nxt);
}

uint32_t verify(vir::Function *f, const vir::Unit *u, common::Buffer *out,
                uint32_t max, bool has_suspends)
{
    vir::VerifyState v = {.function = f,
                          .unit = u,
                          .output = out,
                          .error_maximum = max,
                          .error_count = 0,
                          .value_blocks = f->scratch,
                          .is_stopped = false,
                          .has_suspends = has_suspends};
    bool tiled = true;
    uint32_t expect = 0;

    /* S1 */
    if (f->version != 1)
        vir::verify_fail(&v, "S1", vir::BLOCK_NONE, vir::BLOCK_NONE,
                         "the version is %u, not 1", f->version);
    if (!f->insn_count || f->insns[0].op != vir::Op::Nop ||
        f->insns[0].type != vir::Type::Void || f->insns[0].a || f->insns[0].b ||
        f->insns[0].c) {
        vir::verify_fail(&v, "S1", vir::BLOCK_NONE, vir::BLOCK_NONE,
                         "index 0 is not a nop");
        return v.error_count;
    }
    if (f->constant_count < 1 || f->constant_count > f->insn_count) {
        vir::verify_fail(
            &v, "S1", vir::BLOCK_NONE, vir::BLOCK_NONE,
            "the constant region ends at %u (nins %u): not the layout of 2.3",
            f->constant_count, f->insn_count);
        return v.error_count;
    }
    if (!f->block_count) {
        vir::verify_fail(&v, "S3", vir::BLOCK_NONE, vir::BLOCK_NONE,
                         "the function has no blocks");
        return v.error_count;
    }
    /* S2: the constant region */
    vir::context_get()->constants.clear();
    for (uint32_t i = 1; i < f->constant_count; i++) {
        const vir::Insn *c = &f->insns[i];
        const char *why = nullptr;

        if (!vir::opcode_is_constant(c->op)) {
            const char *selected = nullptr;
            if (vir::opcode_info(c->op).name) {
                selected = vir::opcode_info(c->op).name;
            } else {
                selected = "not an opcode";
            }
            vir::verify_fail(&v, "S2", vir::BLOCK_NONE, vir::BLOCK_NONE,
                             "index %u in the constant region is %s", i,
                             selected);
            continue;
        }
        if (c->flags)
            why = "flags are set";
        switch (c->op) {
        case vir::Op::Iconst:
            if (c->type != vir::Type::I32 && c->type != vir::Type::I64 &&
                c->type != vir::Type::Ptr)
                why = "iconst has type i32, i64 or ptr";
            else if (c->type == vir::Type::I32 && c->c)
                why = "an i32 iconst has c 0";
            else if (c->a)
                why = "iconst has a 0";
            break;
        case vir::Op::Fconst:
            if (c->type != vir::Type::F32 && c->type != vir::Type::F64)
                why = "fconst has type f32 or f64";
            else if (c->type == vir::Type::F32 && c->c)
                why = "an f32 fconst has c 0";
            else if (c->a)
                why = "fconst has a 0";
            break;
        case vir::Op::Symaddr:
            if (c->type != vir::Type::Ptr)
                why = "symaddr has type ptr";
            else if (u && c->a >= u->symbols.size())
                why = "the symbol does not exist";
            break;
        case vir::Op::Slotaddr:
            if (c->type != vir::Type::Ptr)
                why = "slotaddr has type ptr";
            else if (c->a >= f->slot_count)
                why = "the slot does not exist";
            break;
        case vir::Op::Labeladdr:
            if (c->type != vir::Type::Ptr)
                why = "labeladdr has type ptr";
            else if (c->a >= f->block_count)
                why = "the block does not exist";
            else if (!(f->blocks[c->a].flags & vir::VirBlockFlagAddr))
                why = "the block has no VB_ADDR";
            else if (c->b || c->c)
                why = "labeladdr has b and c 0";
            break;
        default:
            break;
        }
        if (why) {
            vir::verify_fail(&v, "S2", vir::BLOCK_NONE, vir::BLOCK_NONE,
                             "constant %u (%s): %s", i,
                             vir::opcode_info(c->op).name, why);
            continue;
        }
        if (vir::constant_find(vir::context_get(), f, c->op, c->type, c->a,
                               c->b, c->c)) {
            vir::verify_fail(&v, "S2", vir::BLOCK_NONE, vir::BLOCK_NONE,
                             "constant %u (%s) is a duplicate", i,
                             vir::opcode_info(c->op).name);
        } else {
            vir::constant_enter(vir::context_get(), *c, i);
        }
    }
    vir::constant_table_rebuild(f);
    /* S3: the blocks tile the block region */
    expect = f->constant_count;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        if (k->first != expect ||
            static_cast<uint64_t>(k->first) + k->insn_count > f->insn_count) {
            vir::verify_fail(
                &v, "S3", b, vir::BLOCK_NONE,
                "the block starts at %u, not at %u (or runs past the function)",
                k->first, expect);
            tiled = false;
            break;
        }
        if (k->insn_count < 1) {
            vir::verify_fail(&v, "S3", b, vir::BLOCK_NONE,
                             "the block is empty");
            tiled = false;
            break;
        }
        expect += k->insn_count;
    }
    if (tiled && expect != f->insn_count) {
        vir::verify_fail(&v, "S3", vir::BLOCK_NONE, vir::BLOCK_NONE,
                         "the blocks end at %u, the function at %u", expect,
                         f->insn_count);
        tiled = false;
    }
    if (!tiled)
        return v.error_count;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = 0; i < k->insn_count; i++) {
            const vir::Insn *x = &f->insns[k->first + i];
            bool last = i + 1 == k->insn_count;

            v.value_blocks[k->first + i] = b;
            if (vir::opcode_is_constant(x->op)) {
                vir::verify_fail(&v, "S1", b, i,
                                 "a constant in the block region");
                v.is_stopped = true;
            } else if (vir::opcode_is_terminator(x->op) != last) {
                vir::verify_fail(
                    &v, "S3", b, i,
                    last ? "the block does not end in a terminator"
                         : "a terminator before the end of the block");
                v.is_stopped = true;
            }
        }
    }
    if (v.is_stopped)
        return v.error_count;
    for (uint32_t i = 0; i < f->constant_count; i++)
        v.value_blocks[i] = vir::BLOCK_NONE;
    /* S4, S5, T, per instruction */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = 0; i < k->insn_count; i++) {
            const vir::Insn *x = &f->insns[k->first + i];

            if (k->parameter_count > k->insn_count) {
                vir::verify_fail(
                    &v, "S4", b, vir::BLOCK_NONE,
                    "the block has %u parameters and %u instructions",
                    k->parameter_count, k->insn_count);
                break;
            }
            if ((i < k->parameter_count) != (x->op == vir::Op::Bparam)) {
                if (i < k->parameter_count)
                    vir::verify_fail(&v, "S4", b, i,
                                     "%s where a block parameter belongs",
                                     vir::verify_opcode_name(x));
                else
                    vir::verify_fail(
                        &v, "S4", b, i,
                        "a block parameter after the first instruction");
                continue;
            }
            if (x->op == vir::Op::Param) {
                const char *e = vir::verify_signature_check(f, f->signature);
                uint32_t ng = 0, w0 = 0, w1 = 0;
                bool ok = false;

                if (b != 0) {
                    vir::verify_fail(&v, "S5", b, i, "param outside block 0");
                    continue;
                }
                if (e) {
                    vir::verify_fail(&v, "S5", b, i,
                                     "the function's signature is bad: %s", e);
                    continue;
                }
                ng = vir::signature_group_count(f->extra[f->signature]);
                if (x->a == vir::GROUP_RESULT) {
                    w0 = f->extra[f->signature + 1];
                    ok = vir::group_kind(w0) == vir::VirGroupSret &&
                         x->b == 0 && x->type == vir::Type::Ptr;
                    if (!ok)
                        vir::verify_fail(
                            &v, "S5", b, i,
                            "param 0xffff is the sret pointer: "
                            "piece 0, type ptr, sret result group");
                } else if (x->a >= ng) {
                    vir::verify_fail(&v, "S5", b, i,
                                     "group %u does not exist (%u groups)",
                                     x->a, ng);
                } else {
                    uint32_t cl = 0;

                    w0 = f->extra[f->signature + 3 + 2 * x->a];
                    w1 = f->extra[f->signature + 4 + 2 * x->a];
                    (void)w1;
                    if (vir::group_kind(w0) == vir::VirGroupReg) {
                        if (x->b < vir::group_piece_count(w0)) {
                            cl = vir::group_class(w0, x->b);
                        } else {
                            cl = 0;
                        }
                        ok = cl && verify_piece_type_is_ok(cl, x->type);
                        if (!ok)
                            vir::verify_fail(&v, "S5", b, i,
                                             "piece %u of group %u does not "
                                             "exist or has type %s",
                                             x->b, x->a,
                                             vir::verify_type_name(x->type));
                    } else if (vir::group_kind(w0) == vir::VirGroupMem) {
                        ok = x->b == 0 && x->type == vir::Type::Ptr;
                        if (!ok)
                            vir::verify_fail(
                                &v, "S5", b, i,
                                "a memory group's param is piece 0 "
                                "of type ptr");
                    } else {
                        vir::verify_fail(&v, "S5", b, i,
                                         "group %u passes nothing", x->a);
                    }
                }
                if (!ok)
                    continue;
            }
            vir::verify_insn_check(&v, b, i, k->first + i);
        }
    }
    if (v.is_stopped)
        return v.error_count;
    /* the graph: block targets in range (T2), then C, D, vir_allocator */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Insn *x =
            &f->insns[f->blocks[b].first + f->blocks[b].insn_count - 1];
        vir::Insn y = *x;
        uint32_t *p = nullptr;

        vir::OperandIterator it = vir::operand_iterator(f, &y, true);
        while ((p = vir::operand_iterator_next(&it)))
            if (*p >= f->block_count) {
                vir::verify_fail(&v, "T2", b, f->blocks[b].insn_count - 1,
                                 "%s: block %u does not exist",
                                 vir::verify_opcode_name(x), *p);
                return v.error_count;
            }
    }
    if (!vir::dominators_build(f)) {
        vir::verify_fail(&v, "T2", vir::BLOCK_NONE, vir::BLOCK_NONE,
                         "the control-flow graph cannot be built");
        return v.error_count;
    }
    vir::verify_graph_check(&v);
    vir::verify_debug_values_check(&v);
    vir::verify_misc_check(&v);
    vir::verify_slots_check(&v);
    if (!v.error_count)
        vir::verify_canonical_check(&v);
    return v.error_count;
}

} // namespace vir
