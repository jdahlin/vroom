/*
 * hoist-loop-values (-O1 and up): what a loop computes again each round from values it does not
 * change is computed once, in front of it.
 *
 *     for (i = 0; i < n; i++)                  t = x / y;
 *         a[i] = b[i] * (x / y);     =>        for (i = 0; i < n; i++)
 *                                                  a[i] = b[i] * t;
 *
 * A natural loop with one block in front of it, the preheader (natural-loop.h).  An instruction
 * moves when it is pure and each operand is a constant, from outside, or moves too.  It then also
 * runs where the loop never would have reached it, so one that overflow makes undefined loses
 * that mark, unless the loop always runs it once it is entered; an integer division, which can trap,
 * moves only then.  So does a call whose result depends on its arguments alone (const-calls);
 * floor and its like always return, and move from anywhere.
 *
 * A value made in front holds a register all through the loop, where the operation held one from
 * there to its reader.  So the values that live through the loop are counted: those the loop
 * reads from outside, its parameters, and what would move, less what only that read.  When they
 * are more than the registers, and more than without the pass, just what a reload costs less than
 * moves: the slow operations (a division, a square root), and a computation of several
 * instructions.  A loop that calls has the registers a call keeps: no float ones.
 *
 * Not worth a register, and left where they are unless something that moves reads them: a
 * comparison (the branch or select reads the flags), a displacement or a scale (an address has room
 * for either; a scale that something else reads, as the bound `n * 4` of a compare, does move), what is no instruction (a truncation, an unsigned extension from 32 bits), a
 * vector of constants (read from memory by its reader), and all of a cold block.
 *
 * Innermost loops first; what leaves one is in the next one out, in the next round.  As LLVM's
 * LICM, which hoists everything and lets later passes sink it again.
 */
#include <algorithm>
#include <array>

#include "library-calls.h"
#include "loop-motion.h"
#include "port/reserve.h"
#include "vir/register-allocation.h"

namespace vir
{

namespace
{

/* what is known of a value, for the loop at hand */
constexpr uint32_t
    INVARIANT = 1, /* computed in the loop from what is outside */
    READ = 2,      /* by something that stays */
    MOVES = 4,
    COMPUTED = 8, /* ... that has no room for a scale: no address, no sum */
    BITS = 4;

enum class Taken { Nothing, DearerThanReload, All };

using ClassCounts = std::array<uint32_t, 2>; /* integers, floats */

struct Values : LoopMotion {
    uint32_t *order = nullptr; /* the loop's blocks, in order */
    uint32_t count = 0;
    /* per value: its bits, over the number of the loop they are for */
    uint32_t *known = nullptr;
    uint32_t loop_number = 0;
    bool calls = false; /* a call stays in the loop */
    const vir::PassContext *ctx = nullptr;
    /* runs[] tells which blocks run whenever the loop is entered; there is a cycle inside, behind the header */
    bool certain = false, inner_cycle = false;

    /* b runs whenever the loop of header is entered */
    bool is_reached(uint32_t b, uint32_t header) const
    {
        return certain && runs[b] == stamp && (!inner_cycle || b == header);
    }
    uint32_t bits(uint32_t v) const
    {
        if (known[v] >> BITS != loop_number)
            return 0;
        return known[v] & ((1u << BITS) - 1);
    }
    void add(uint32_t v, uint32_t bit)
    {
        known[v] = loop_number << BITS | bits(v) | bit;
    }
    bool stays_constant(uint32_t v) const
    {
        return !hoist_is_inside(this, v) || (bits(v) & INVARIANT);
    }
};

bool is_division(const vir::Insn &in)
{
    return in.op == vir::Op::Sdiv || in.op == vir::Op::Udiv ||
           in.op == vir::Op::Srem || in.op == vir::Op::Urem;
}

/* its result depends on its arguments alone (const-calls) */
bool is_const_call(const vir::Function *f, const vir::Insn &in)
{
    return in.op == vir::Op::Call && is_const_of_operands(f, in) &&
           in.type != vir::Type::Void && in.type != vir::Type::Multi;
}

bool is_slow(const vir::Function *f, const vir::Insn &in)
{
    return in.op == vir::Op::Fdiv || in.op == vir::Op::Fsqrt ||
           is_division(in) || is_const_call(f, in);
}

/* in may run where the program would not have (and when: VIR 7.3); reached: the program does run
   it, if not yet */
bool is_movable(const Values &s, const vir::Insn &in, bool reached)
{
    const vir::Function *f = s.f;

    if (is_division(in) && !vir::type_is_vector(in.type))
        return reached;
    /* (what a program declares const may loop for ever) */
    if (is_const_call(f, in))
        return reached || vir::rounding_call(f, s.ctx, in);
    if ((vir::opcode_info(in.op).effects &
         ~static_cast<uint32_t>(vir::VirEffectF | vir::VirEffectUf)) !=
            vir::VirEffectP ||
        in.type == vir::Type::Void || in.type == vir::Type::Multi)
        return false;
    return !(f->flags & vir::VirFunctionFlagFenv) || !vir::may_raise(in.op);
}

/* in is worth a register all through a loop; computed: read by more than addresses and sums */
bool is_worth_register(const vir::Function *f, const vir::Insn &in,
                       bool computed)
{
    int64_t k = 0;
    switch (in.op) {
    case vir::Op::Trunc:
    case vir::Op::Bitcast:
    case vir::Op::P2i:
    case vir::Op::I2p:
    case vir::Op::Icmp:
    case vir::Op::Fcmp:
    case vir::Op::Vhalf:
    case vir::Op::Vconst:
        return false;
    case vir::Op::Ext:
        return (in.flags & vir::VirInsnFlagMs) ||
               VIR_INSN_FLAG_WIDTH_LOG2(in.flags) < 2;
    case vir::Op::Vsplat:
        return in.a >= f->constant_count;
    case vir::Op::Ptradd:
        return in.b >= f->constant_count;
    case vir::Op::Shl:
        return computed || !hoist_constant(f, in.b, &k) || k > 3;
    case vir::Op::Mul:
        return computed || !hoist_constant(f, in.b, &k) ||
               (k != 2 && k != 4 && k != 8);
    default:
        return true;
    }
}

/* in, invariant, and what it reads of the loop take more than one instruction */
bool is_chain(const Values &s, vir::Insn *in)
{
    vir::OperandIterator it = {};
    const uint32_t *o = nullptr;

    vir::operand_iterator_init(&it, s.f, in, false);
    while ((o = vir::operand_iterator_next(&it))) {
        if (*o >= s.f->constant_count && (s.bits(*o) & INVARIANT) &&
            is_worth_register(s.f, s.f->insns[*o], true))
            return true;
    }
    return false;
}

/* the instructions that could move; whether there is any */
bool invariants_find(Values *s, uint32_t header)
{
    const vir::Function *f = s->f;
    bool any = false;

    s->calls = false;
    for (uint32_t i = 0; i < s->count; i++) {
        const vir::Block &k = f->blocks[s->order[i]];
        const bool reached = s->is_reached(s->order[i], header);

        for (uint32_t v = k.first + k.parameter_count;
             v < k.first + k.insn_count; v++) {
            vir::Insn in = f->insns[v];

            const bool calls =
                vir::op_is_call(in.op) && !(k.flags & vir::VirBlockFlagCold);
            if ((s->home[v] & HOIST_MOVED) || !is_movable(*s, in, reached)) {
                s->calls = s->calls || calls;
                continue;
            }
            vir::OperandIterator it = {};
            const uint32_t *o = nullptr;
            bool constant = true, invariant = true;
            vir::operand_iterator_init(&it, s->f, &in, false);
            while ((o = vir::operand_iterator_next(&it))) {
                constant = constant && *o < f->constant_count;
                invariant = invariant && s->stays_constant(*o);
            }
            /* (of constants alone: the simplifier's, or hoist-loop-constants') */
            if (!invariant || constant) {
                s->calls = s->calls || calls;
                continue;
            }
            s->add(v, INVARIANT);
            any = true;
        }
    }
    return any;
}

/* marks what moves when `taken` does, and counts the values that then live through the loop */
ClassCounts values_choose(Values *s, uint32_t header, Taken taken, bool *any)
{
    vir::Function *f = s->f;
    ClassCounts through = {};

    *any = false;
    for (uint32_t i = 0; i < f->blocks[header].parameter_count; i++)
        through[vir::register_class(
            f->insns[f->blocks[header].first + i].type)]++;
    /* (readers before what they read) */
    for (uint32_t i = s->count; i-- > 0;) {
        const vir::Block &k = f->blocks[s->order[i]];
        const bool cold = k.flags & vir::VirBlockFlagCold;

        for (uint32_t v = k.first + k.insn_count;
             v-- > k.first + k.parameter_count;) {
            vir::Insn *in = &f->insns[v];
            const uint32_t bits = s->bits(v);

            if (s->home[v] & HOIST_MOVED)
                continue;
            if ((bits & INVARIANT) && (bits & READ) && !(bits & MOVES) &&
                !cold && is_worth_register(f, *in, bits & COMPUTED) &&
                (taken == Taken::All ||
                 (taken == Taken::DearerThanReload &&
                  (is_slow(s->f, *in) || is_chain(*s, in)))))
                s->add(v, MOVES);
            const bool moves = s->bits(v) & MOVES;
            *any = *any || moves;
            if (moves && (bits & READ))
                through[vir::register_class(in->type)]++;
            vir::OperandIterator it = {};
            const uint32_t *o = nullptr;
            vir::operand_iterator_init(&it, f, in, false);
            while ((o = vir::operand_iterator_next(&it))) {
                if (*o < f->constant_count)
                    continue;
                const bool inside = hoist_is_inside(s, *o);
                if (moves) {
                    if (inside)
                        s->add(*o, MOVES);
                    continue;
                }
                if (!inside && !(s->bits(*o) & READ))
                    through[vir::register_class(f->insns[*o].type)]++;
                s->add(*o, READ);
                if (in->op != vir::Op::Ptradd && in->op != vir::Op::Add)
                    s->add(*o, COMPUTED);
            }
        }
    }
    return through;
}

/* no more values than registers, or than there were */
bool fits(const Values *s, const ClassCounts &now, const ClassCounts &before)
{
    ClassCounts registers = {11, 12};
    if (s->f->target != vir::Target::X8664linux)
        registers = {24, 26};
    if (s->calls) {
        registers = {5, 0};
        if (s->f->target != vir::Target::X8664linux)
            registers = {9, 7};
    }
    for (uint32_t c = 0; c < now.size(); c++)
        if (now[c] > registers[c] && now[c] > before[c])
            return false;
    return true;
}

/* takes what is worth it out of the loop of `header`, to block pre; whether there was any */
bool loop_values_move(Values *s, uint32_t header, uint32_t pre)
{
    vir::Function *f = s->f;

    std::copy(s->queue, s->queue + s->count, s->order);
    std::sort(s->order, s->order + s->count,
              [](uint32_t a, uint32_t b) { return a < b; });
    /* (a first test that is known to go on: the body runs then too) */
    uint32_t without = VIR_BLOCK_NONE;
    if (loop_first_round_runs(s, header, pre))
        without = header;
    s->inner_cycle = false;
    s->certain = loop_is_plain(f, *s, s->count, true) &&
                 hoist_runs_mark(s, header, s->count, without, &s->inner_cycle);
    s->loop_number++;
    if (!invariants_find(s, header))
        return false;
    bool any = false, none = false;
    ClassCounts now = values_choose(s, header, Taken::All, &any);
    if (!any)
        return false;
    /* (any count of the registers but the smallest loops': counted again without) */
    if (!fits(s, now, {})) {
        s->loop_number++;
        invariants_find(s, header);
        const ClassCounts before =
            values_choose(s, header, Taken::Nothing, &none);
        Taken taken = Taken::DearerThanReload;
        if (fits(s, now, before))
            taken = Taken::All;
        s->loop_number++;
        invariants_find(s, header);
        values_choose(s, header, taken, &any);
        if (!any)
            return false;
    }
    for (uint32_t i = 0; i < s->count; i++) {
        const uint32_t b = s->order[i];
        const vir::Block &k = f->blocks[b];
        const bool runs = s->is_reached(b, header);

        for (uint32_t v = k.first + k.parameter_count;
             v < k.first + k.insn_count; v++) {
            if (!(s->bits(v) & MOVES))
                continue;
            vir::Insn &in = f->insns[v];
            const vir::OpcodeInfo &info = vir::opcode_info(in.op);
            if (!runs && (info.effects & vir::VirEffectUf))
                in.flags &= static_cast<uint16_t>(~info.flags_mask);
            motion_move(s, v, pre);
        }
    }
    return true;
}

/* one round over the loops, innermost first; whether anything moved (and the edit's result) */
bool values_round(vir::Function *f, vir::PassContext *ctx, bool *failed)
{
    vir::Context *x = vir::context_get();
    thread_local uint32_t *known;
    thread_local uint32_t loop_number;
    Values values = {};
    bool any = false;

    if (!vir::dominators_build(f))
        return false;
    if (!known)
        known = static_cast<uint32_t *>(
            port::vreserve(static_cast<size_t>(VIR_MAX_INS) * sizeof(uint32_t),
                           "vir: hoist-loop-values"));
    values.ctx = ctx;
    hoist_values_home(&values, f, ctx);
    values.order = x->bs[8];
    values.known = known;
    values.loop_number = loop_number;
    motion_begin(&values, x->bs[10]);
    /* a later header is the inner one */
    for (uint32_t h = f->block_count; h-- > 1;) {
        uint32_t pre = 0;

        values.count = values.find(h, &pre);
        if (values.count && !(f->blocks[pre].flags & vir::VirBlockFlagCold))
            any = loop_values_move(&values, h, pre) || any;
    }
    loop_number = values.loop_number;
    if (!any)
        return false;
    *failed = !motion_apply(&values, ctx);
    return true;
}

} // namespace

bool hoist_loop_values_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    for (uint32_t round = 0; round < std::max<uint32_t>(ctx->budget, 1);
         round++) {
        bool failed = false;

        if (!values_round(f, ctx, &failed))
            break;
        changed = true;
        if (failed)
            break;
    }
    return changed;
}

} // namespace vir
