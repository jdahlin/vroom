/*
 * unroll-two: a small vector loop of an even, constant trip count runs its body twice a round, as
 * clang's partial unrolling does with such a loop.
 *
 *     b1(o:i64):                         b1(o:i64):
 *       c = icmp.uge o, 6144               c = icmp.uge o, 6144
 *       brif c, out, body                  brif c, out, body
 *     body:                       =>     body:
 *       ... reads o ...                    ... reads o ...
 *       o1 = add o, 32                     o1 = add o, 32
 *       br b1(o1)                          ... reads o1 ...
 *                                          o2 = add o1, 32
 *                                          br b1(o2)
 *
 * Stockfish's NNUE accumulator update runs 192 rounds of four vector instructions; the counter's
 * add, compare and branch were a third of each round, where clang's loop pays them every other
 * vector.  The test between the two copies is left out: the count is even, so the first copy is
 * never the last.
 *
 * The loop: a header h with two predecessors, the preheader P (a br) and the body B (a br back),
 * where h ends in a brif of `icmp p, N` to B and to a block outside, B's only predecessor is h,
 * p is h's parameter with a constant from P and `add p, c` from B (c > 0), and N is a constant.
 * The rounds stay while p < N or p <= N (signed or unsigned, on either edge of the brif); their
 * count T comes from the constants, and p's last value must not wrap.  Only when T is even and at
 * least UNROLL_TWO_TRIPS_MIN, B has a vector value (the scalar loops are left as they are for now)
 * and h's and B's instructions are at most UNROLL_TWO_SIZE, none with an effect beyond memory
 * reads and writes (no call, asm, atomic, volatile access) and none with an operand list.
 *
 * The rewrite rebuilds B on the editing layer: its instructions, then h's and B's again with h's
 * parameters read as B's arguments to them (the second round), then the br with the second
 * round's arguments; the second round's step is `add p, 2c`.  h's copy of the compare is left
 * unread (dead_values_remove).  Every loop of the function is found first and unrolled in one
 * edit (at most UNROLL_TWO_EDITS), so none is unrolled twice.
 */
#include "common/int128.h"
#include <algorithm>
#include <array>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t UNROLL_TWO_SIZE = 40, UNROLL_TWO_PARAMETERS = 16,
                   UNROLL_TWO_EDITS = 16;
constexpr int64_t UNROLL_TWO_TRIPS_MIN = 4;

struct Twice {
    uint32_t header, pre, body;
    /* the second round's values: from[k] is read as to[k] */
    std::array<uint32_t, 2 * UNROLL_TWO_SIZE + UNROLL_TWO_PARAMETERS> from, to;
    uint32_t mapped;
    /* per parameter of h: the constant K of B's argument `add p, K`, 0 if it is not one */
    std::array<uint32_t, UNROLL_TWO_PARAMETERS> step;
    uint32_t h_first, list; /* h's first parameter, B's br's arguments */
};

bool two_constant(const vir::Function *f, uint32_t v, uint64_t *k)
{
    const vir::Insn *c = &f->insns[v];

    if (v >= f->constant_count || c->op != vir::Op::Iconst)
        return false;
    *k = c->b | static_cast<uint64_t>(c->c) << 32;
    return true;
}

/* k as a value of type t, signed or not */
common::Int128 two_value(uint64_t k, vir::Type t, bool is_signed)
{
    if (t == vir::Type::I32) {
        if (is_signed)
            return static_cast<int32_t>(k);
        return static_cast<uint32_t>(k);
    }
    if (is_signed)
        return static_cast<int64_t>(k);
    return k;
}

/* in can be made again with its operands renamed: no effect beyond memory, no operand list */
bool two_copyable(const vir::Insn *in)
{
    const vir::OpcodeInfo &info = vir::opcode_info(in->op);

    if (info.effects & (vir::VirEffectC | vir::VirEffectT | vir::VirEffectA))
        return false;
    for (uint8_t kind : info.operand_kinds)
        if (kind == vir::VirOperandKindExt || kind == vir::VirOperandKindSig ||
            kind == vir::VirOperandKindGrp || kind == vir::VirOperandKindTpl ||
            kind == vir::VirOperandKindBlk)
            return false;
    switch (in->op) {
    case vir::Op::Call:
    case vir::Op::Asm:
    case vir::Op::VaStart:
    case vir::Op::VaArg:
    case vir::Op::Barrier:
    case vir::Op::Labeladdr:
    case vir::Op::Setjmp:
    case vir::Op::Alloca:
    case vir::Op::Stacksave:
    case vir::Op::Stackrestore:
    case vir::Op::Bparam:
    case vir::Op::Param:
        return false;
    case vir::Op::Load:
    case vir::Op::Store:
        return !(in->flags & vir::VirInsnFlagVol);
    default:
        return true;
    }
}

/* the instructions of block b between its parameters and its terminator: whether each can be
   made again, their count added to *size and whether one is a vector to *vector */
bool two_block_copyable(const vir::Function *f, uint32_t b, uint32_t *size,
                        bool *vector)
{
    const vir::Block *k = &f->blocks[b];
    uint32_t t = vir::block_terminator(f, b);

    for (uint32_t v = k->first + k->parameter_count; v < t; v++) {
        if (!two_copyable(&f->insns[v]) || ++*size > UNROLL_TWO_SIZE)
            return false;
        *vector = *vector || vir::type_is_vector(f->insns[v].type);
    }
    return true;
}

/* the rounds h's compare lets the loop run, from p's constants; 0: not known or it may wrap */
int64_t two_trips(vir::Function *f, uint32_t h, uint32_t body, uint32_t j,
                  uint64_t first, uint64_t step)
{
    const vir::Insn *br = &f->insns[vir::block_terminator(f, h)];
    const vir::Insn *cmp = &f->insns[br->a];
    uint32_t p = f->blocks[h].first + j;
    uint64_t n = 0;

    if (cmp->op != vir::Op::Icmp || cmp->a != p || !two_constant(f, cmp->b, &n))
        return 0;
    vir::IntCondition code = vir::int_condition(cmp);

    /* the code that holds while the loop goes on */
    if (br->c == body) {
        switch (code) {
        case vir::IntCondition::Uge:
            code = vir::IntCondition::Ult;
            break;
        case vir::IntCondition::Ugt:
            code = vir::IntCondition::Ule;
            break;
        case vir::IntCondition::Sge:
            code = vir::IntCondition::Slt;
            break;
        case vir::IntCondition::Sgt:
            code = vir::IntCondition::Sle;
            break;
        default:
            return 0;
        }
    } else if (code != vir::IntCondition::Ult &&
               code != vir::IntCondition::Ule &&
               code != vir::IntCondition::Slt &&
               code != vir::IntCondition::Sle) {
        return 0;
    }
    bool is_signed =
        code == vir::IntCondition::Slt || code == vir::IntCondition::Sle;
    vir::Type t = f->insns[p].type;
    common::Int128 k0 = two_value(first, t, is_signed),
                   c = two_value(step, t, is_signed),
                   limit = two_value(n, t, is_signed) +
                           (code == vir::IntCondition::Ule ||
                            code == vir::IntCondition::Sle);
    common::Int128 most = 0;

    if (c <= 0 || k0 >= limit)
        return 0;
    if (t == vir::Type::I32 && is_signed) {
        most = INT32_MAX;
    } else if (t == vir::Type::I32) {
        most = UINT32_MAX;
    } else if (is_signed) {
        most = INT64_MAX;
    } else {
        most = UINT64_MAX;
    }
    common::Int128 trips = (limit - k0 + c - 1) / c;

    if (k0 + trips * c > most || trips > INT64_MAX)
        return 0;
    return static_cast<int64_t>(trips);
}

/* whether h heads a loop to unroll, into *W */
bool two_loop(vir::Function *f, uint32_t h, Twice *twice)
{
    const vir::Block *hb = &f->blocks[h];
    uint32_t ht = vir::block_terminator(f, h);

    if (hb->predecessor_count != 2 || !hb->parameter_count ||
        hb->parameter_count > UNROLL_TWO_PARAMETERS || !ht ||
        f->insns[ht].op != vir::Op::Brif ||
        (hb->flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return false;
    uint32_t p0 = f->extra[hb->predecessor_first],
             p1 = f->extra[hb->predecessor_first + 1], body = 0, pre = 0;

    if (f->insns[ht].b == p0 || f->insns[ht].c == p0) {
        body = p0;
        pre = p1;
    } else {
        body = p1;
        pre = p0;
    }
    const vir::Insn *br = &f->insns[ht];
    uint32_t bt = vir::block_terminator(f, body),
             pt = vir::block_terminator(f, pre);

    if (body == h || pre == h || br->b == br->c ||
        (br->b != body && br->c != body) ||
        f->blocks[body].predecessor_count != 1 || !bt || !pt ||
        f->insns[bt].op != vir::Op::Br || f->insns[bt].a != h ||
        f->insns[pt].op != vir::Op::Br || f->insns[pt].a != h ||
        f->blocks[body].parameter_count ||
        (f->blocks[pre].flags & vir::VirBlockFlagLpad))
        return false;
    uint32_t size = 0;
    bool vector = false;

    if (!two_block_copyable(f, h, &size, &vector) ||
        !two_block_copyable(f, body, &size, &vector) || !vector)
        return false;
    for (uint32_t j = 0; j < hb->parameter_count; j++) {
        uint32_t next = f->extra[f->insns[bt].c + j],
                 init = f->extra[f->insns[pt].c + j];
        const vir::Insn *a = &f->insns[next];
        uint64_t first = 0, step = 0;

        if (a->op != vir::Op::Add || a->a != hb->first + j ||
            !two_constant(f, a->b, &step) || !two_constant(f, init, &first))
            continue;
        int64_t trips = two_trips(f, h, body, j, first, step);

        if (trips >= UNROLL_TWO_TRIPS_MIN && !(trips & 1)) {
            twice->header = h;
            twice->pre = pre;
            twice->body = body;
            return true;
        }
    }
    return false;
}

/* v as the second round reads it */
uint32_t two_renamed(const Twice *twice, uint32_t v)
{
    for (uint32_t k = 0; k < twice->mapped; k++)
        if (twice->from[k] == v)
            return twice->to[k];
    return v;
}

/* the parameter of h that v is, with a step; UNROLL_TWO_PARAMETERS: none */
uint32_t two_stepped(const Twice *twice, uint32_t v, uint32_t np)
{
    if (v < twice->h_first || v >= twice->h_first + np ||
        !twice->step[v - twice->h_first])
        return UNROLL_TWO_PARAMETERS;
    return v - twice->h_first;
}

/* the second round's copy of v: the step add p, K is add p, 2K (the round's start, not the
   first round's sum: the br's argument is then no step of p, so the loop is not taken again);
   otherwise v with its operands renamed */
vir::Insn two_second(vir::Editor &ed, const vir::Function *f,
                     const Twice *twice, uint32_t v, uint32_t np)
{
    vir::Insn y = f->insns[v];
    const vir::Insn *in = &f->insns[v];
    uint32_t j = two_stepped(twice, in->a, np);

    if (in->op == vir::Op::Add && j != UNROLL_TWO_PARAMETERS &&
        f->extra[twice->list + j] == v) {
        uint64_t k = 0;

        two_constant(f, in->b, &k);
        y.b = ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                  .type = in->type,
                                  .b = static_cast<uint32_t>(2 * k),
                                  .c = static_cast<uint32_t>((2 * k) >> 32)},
                        v);
        return y;
    }
    vir::OperandIterator it;

    vir::operand_iterator_init(&it, ed.f, &y, false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
        *o = two_renamed(twice, *o);
    return y;
}

/* block b's instructions [first, t) made again for the second round, at the end of the open
   block */
/* the records before v, for the second round (D5a) */
void two_debug_values(vir::Editor &ed, const Twice *twice, uint32_t v)
{
    vir::Function *f = ed.f;
    const vir::DebugValue *first = f->debug_values,
                          *last = first + ed.old_debug_value_count;
    const vir::DebugValue *r = std::lower_bound(
        first, last, v,
        [](const vir::DebugValue &d, uint32_t q) { return d.before < q; });

    for (auto k = static_cast<uint32_t>(r - first);
         k < ed.old_debug_value_count && f->debug_values[k].before == v; k++) {
        vir::DebugValue d = f->debug_values[k];

        if (d.value)
            ed.debug_value_add(d.variable, two_renamed(twice, d.value));
        else if (f->debug_value_count < VIR_MAX_DEBUG_VALUE)
            f->debug_values[f->debug_value_count++] =
                vir::DebugValue{.before = f->insn_count,
                                .variable = d.variable,
                                .value = 0,
                                .sequence = 0,
                                .constant = d.constant};
    }
}

void two_round(vir::Editor &ed, const vir::Function *f, Twice *twice,
               uint32_t first, uint32_t t, uint32_t np)
{
    for (uint32_t v = first; v < t; v++) {
        two_debug_values(ed, twice, v);
        vir::Insn y = two_second(ed, f, twice, v, np);

        twice->from[twice->mapped] = v;
        twice->to[twice->mapped++] = ed.insert(y, v);
    }
    two_debug_values(ed, twice, t);
}

/* W's body rebuilt with the two rounds; false if its argument list could not be made */
bool two_apply(vir::Editor &ed, vir::Function *f, Twice *twice)
{
    const vir::Block *hb = &f->blocks[twice->header];
    uint32_t np = hb->parameter_count, h_first = hb->first,
             h_t = vir::block_terminator(f, twice->header),
             b_first = f->blocks[twice->body].first,
             b_t = vir::block_terminator(f, twice->body),
             list = f->insns[b_t].c;
    std::array<uint32_t, UNROLL_TWO_PARAMETERS> args;

    ed.block_restart(twice->body);
    for (uint32_t v = b_first; v < b_t; v++)
        ed.copy(v);
    /* the second round: h's parameters are the first round's arguments (old values: the
       editor's map takes them to the copies) */
    twice->mapped = 0;
    twice->h_first = h_first;
    twice->list = list;
    for (uint32_t j = 0; j < np; j++) {
        const vir::Insn *a = &f->insns[f->extra[list + j]];
        uint64_t k = 0;

        twice->step[j] = 0;
        if (a->op == vir::Op::Add && a->a == h_first + j &&
            two_constant(f, a->b, &k) && a->b)
            twice->step[j] = a->b;
        twice->from[twice->mapped] = h_first + j;
        twice->to[twice->mapped++] = f->extra[list + j];
    }
    two_round(ed, f, twice, h_first + np, h_t, np);
    two_round(ed, f, twice, b_first, b_t, np);
    for (uint32_t j = 0; j < np; j++)
        args[j] = two_renamed(twice, f->extra[list + j]);
    uint32_t made = vir::extra_add(f, args.data(), np);

    if (!made)
        return false;
    ed.insert(vir::Insn{.op = vir::Op::Br,
                        .type = vir::Type::Void,
                        .a = twice->header,
                        .c = made},
              b_t);
    return true;
}

} // namespace

bool unroll_two_run(vir::Function *f, vir::PassContext *ctx)
{
    /* every loop at once, in one edit: a loop unrolled once is not found again */
    std::array<Twice, UNROLL_TWO_EDITS> loops;
    uint32_t n = 0;

    if (!vir::cfg_build(f))
        return false;
    for (uint32_t h = 1; h < f->block_count && n < loops.size(); h++)
        if (two_loop(f, h, &loops[n]))
            n++;
    if (!n)
        return false;
    vir::Editor ed(f);

    for (uint32_t i = 0; i < n; i++)
        if (!two_apply(ed, f, &loops[i]))
            ed.failed = true;
    ctx->changes += ed.changes;
    if (ed.finish())
        vir::dead_values_remove(f);
    return true;
}

} // namespace vir
