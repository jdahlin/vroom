/*
 * slot-address-loads (doc/PLAN-vir-passes.md P5, the port of codegen/vir/load-of-slot-address.cpp):
 * a load through a pointer that is one of several frame slots' addresses (a select or a block
 * parameter of them: an inlined std::min, max or clamp returning a reference to an argument)
 * loads the values instead and chooses between them.  The addresses then go no further, so
 * promote-again turns the slots into SSA values.  Loading a slot that is not chosen is safe: a
 * frame slot can always be read.
 *
 * A load is rewritten only when its whole tree of selects and parameters ends in slot addresses
 * whose slots nothing writes between where the tree merges and the load.  The rewrite then goes
 * one level a round, on the editing layer (vir/edit.h): load(select c, x, y) becomes select c,
 * load x, load y in place; load(parameter p of block m) becomes a new parameter of m, its
 * argument from each predecessor a load at that predecessor's end.  The loads made are of the
 * subtrees, which the next round rewrites in turn.  Each block is rebuilt at most once a round:
 * all of its loads through a select (that rewrite edits only the load's block), or one load
 * through a parameter (that one edits the parameter's block and its predecessors too).
 *
 * At the end, the selects, i2p, p2i and block parameters that only passed a pointer on and
 * that nothing reads any more go: promotion counts any use of a slot's address as an escape.
 *
 * Scratch: thread-local arrays reserved once (MAP_NORESERVE).
 */
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir::slot_address_loads
{

namespace
{

constexpr int LOAD_DEPTH = 6;
constexpr uint32_t LOAD_LEAVES = 8; /* loads one rewritten load may become */
constexpr uint32_t ROUNDS = LOAD_DEPTH + 2;

/* what a round does to a block */
struct Action {
    uint32_t
        load; /* the load through a parameter rewritten in this block, 0 none */
    uint32_t
        merge; /* that load's pointer is a parameter of this block + 1, 0 a select */
    uint32_t
        parameter; /* a load through this block's parameter: it gets a new one, 0 none */
    uint32_t
        pred_load; /* the load whose new parameter this block's br passes an argument to */
    uint32_t pred_arg;   /* ... the address that argument loads */
    uint32_t pred_count; /* ... the target's parameters before */
    uint32_t round;      /* the round that claimed the block, + 1 */
    bool
        selects; /* loads through a select are rewritten here (State::select_round) */
};

struct State {
    uint32_t *block_of; /* per instruction */
    Action *action;     /* per block */
    uint32_t *live;     /* per instruction: the sweep's mark */
    uint32_t *stack;    /* per instruction */
    uint32_t *
        select_round; /* per instruction: the round that rewrites this load through a
                               select, + 1 */
    uint32_t *made; /* per block: the new parameter it got this round */
    uint32_t *list; /* a br's new argument list */
};

thread_local State state;

template <typename T> void reserve(T *&p, uint64_t n)
{
    if (!p)
        p = static_cast<T *>(port::vreserve(static_cast<size_t>(n) * sizeof(T),
                                            "vir: slot-address-loads"));
}

void state_reserve()
{
    reserve(state.block_of, VIR_MAX_INS);
    reserve(state.action, VIR_MAX_BLK);
    reserve(state.live, VIR_MAX_INS);
    reserve(state.stack, VIR_MAX_INS);
    reserve(state.select_round, VIR_MAX_INS);
    reserve(state.made, VIR_MAX_BLK);
    reserve(state.list, VIR_MAX_BPARAM + 1);
}

/* v without the pointer/integer round trip of an inlined call's pointer argument */
uint32_t pointer_of(const vir::Function *f, uint32_t v)
{
    while (v < f->insn_count &&
           (f->insns[v].op == vir::Op::I2p || f->insns[v].op == vir::Op::P2i))
        v = f->insns[v].a;
    return v;
}

/* value v is block parameter number *j of its block */
bool parameter_of(const vir::Function *f, uint32_t v, uint32_t *j)
{
    if (v < f->constant_count || v >= f->insn_count ||
        f->insns[v].op != vir::Op::Bparam)
        return false;
    const vir::Block *k = &f->blocks[state.block_of[v]];

    *j = v - k->first;
    return *j < k->parameter_count && k->predecessor_count;
}

/* the br that ends block b (a target with parameters is reached only by one, rule C4), or 0 */
uint32_t br_of(const vir::Function *f, uint32_t b)
{
    uint32_t t = vir::block_terminator(f, b);

    if (!t || f->insns[t].op != vir::Op::Br)
        return 0;
    return t;
}

/* whether no instruction of block b before `at` (the block's end if not in it) writes memory */
bool unwritten(const vir::Function *f, uint32_t b, uint32_t at)
{
    const vir::Block *k = &f->blocks[b];

    for (uint32_t i = k->first + k->parameter_count;
         i < k->first + k->insn_count && i != at; i++) {
        const vir::Insn *x = &f->insns[i];

        if (vir::opcode_info(x->op).effects &
            (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA |
             vir::VirEffectF))
            return false;
        if (x->op == vir::Op::Load && (x->flags & vir::VirInsnFlagVol))
            return false;
    }
    return true;
}

/*
 * Whether v, read at the point before instruction `at` of block b (0: b's end), is a tree of
 * slot addresses whose slots hold there what they held where the tree merges.
 */
bool possible(const vir::Function *f, uint32_t v, uint32_t b, uint32_t at,
              uint32_t size, uint64_t align, int depth, uint32_t *leaves)
{
    uint32_t slot = 0, j = 0;
    int64_t offset = 0;

    v = pointer_of(f, v);
    if (vir::alias::slot_address(f, v, &slot, &offset)) {
        (*leaves)++;
        /* (a negative offset is outside the slot: a load of an arm not chosen would read
           before it) */
        /* (and as aligned as the load says: each leaf's load makes that claim) */
        return *leaves <= LOAD_LEAVES && slot < f->slot_count && offset >= 0 &&
               static_cast<uint64_t>(offset) + size <= f->slot[slot].size &&
               f->slot[slot].align >= align &&
               static_cast<uint64_t>(offset) % align == 0;
    }
    if (depth >= LOAD_DEPTH || v >= f->insn_count)
        return false;
    const vir::Insn *x = &f->insns[v];

    if (x->op == vir::Op::Select)
        return possible(f, x->b, b, at, size, align, depth + 1, leaves) &&
               possible(f, x->c, b, at, size, align, depth + 1, leaves);
    if (!parameter_of(f, v, &j))
        return false;
    /* back from the load to the parameter's block, nothing writing */
    uint32_t merge = state.block_of[v];
    for (int steps = 0;; steps++) {
        if (!unwritten(f, b, at))
            return false;
        if (b == merge)
            break;
        if (f->blocks[b].predecessor_count != 1 || steps >= 8)
            return false;
        b = f->extra[f->blocks[b].predecessor_first];
        at = 0;
    }
    const vir::Block *m = &f->blocks[merge];

    for (uint32_t k = 0; k < m->predecessor_count; k++) {
        uint32_t p = f->extra[m->predecessor_first + k], br = br_of(f, p);

        if (!br || !possible(f, f->extra[f->insns[br].c + j], p, 0, size, align,
                             depth + 1, leaves))
            return false;
    }
    return true;
}

/* whether some load reads through a select or a block parameter: the others need no CFG */
bool candidates(const vir::Function *f)
{
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        if (f->insns[i].op != vir::Op::Load)
            continue;
        uint32_t pointer = pointer_of(f, f->insns[i].a);

        if (pointer < f->insn_count &&
            (f->insns[pointer].op == vir::Op::Select ||
             f->insns[pointer].op == vir::Op::Bparam))
            return true;
    }
    return false;
}

/* whether block b is free this round (claimed by no rewrite yet) */
bool block_free(uint32_t b, uint32_t round)
{
    return state.action[b].round != round + 1;
}

void block_claim(uint32_t b, uint32_t round)
{
    if (state.action[b].round != round + 1)
        state.action[b] = Action{.load = 0,
                                 .merge = 0,
                                 .parameter = 0,
                                 .pred_load = 0,
                                 .pred_arg = 0,
                                 .pred_count = 0,
                                 .round = round + 1,
                                 .selects = false};
}

/* whether block b takes another load through a select this round: free, or claimed by such
   loads alone */
bool block_takes_select(uint32_t b, uint32_t round)
{
    const Action &a = state.action[b];

    return block_free(b, round) ||
           (a.selects && !a.load && !a.parameter && !a.pred_load);
}

/* the loads this round rewrites, each claiming the blocks it edits; whether there is one */
bool round_plan(vir::Function *f, uint32_t round)
{
    bool any = false;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            state.block_of[i] = b;
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t q = k->first + k->parameter_count;
             q < k->first + k->insn_count; q++) {
            const vir::Insn *load = &f->insns[q];

            if (load->op != vir::Op::Load ||
                (load->flags & vir::VirInsnFlagVol))
                continue;
            uint32_t pointer = pointer_of(f, load->a), j = 0, leaves = 0;
            uint32_t size = vir::alias::access_bytes(f, load);
            bool select = pointer < f->insn_count &&
                          f->insns[pointer].op == vir::Op::Select;

            if ((!select && !parameter_of(f, pointer, &j)) || size > 8 ||
                (select && !block_takes_select(b, round)) ||
                (!select && !block_free(b, round)) ||
                !possible(f, pointer, b, q, size,
                          1ull << VIR_INSN_FLAG_ALIGN_LOG2(load->flags), 0,
                          &leaves))
                continue;
            if (select) {
                block_claim(b, round);
                state.action[b].selects = true;
                state.select_round[q] = round + 1;
                any = true;
                continue;
            }
            /* the parameter's block and its predecessors, all free (b may be among them) */
            uint32_t merge = state.block_of[pointer];
            const vir::Block *m = &f->blocks[merge];
            bool free = block_free(merge, round);

            for (uint32_t e = 0; e < m->predecessor_count && free; e++)
                free = block_free(f->extra[m->predecessor_first + e], round);
            /* (the merge takes one more parameter before the sweep drops any) */
            if (!free || m->parameter_count >= VIR_MAX_BPARAM)
                continue;
            block_claim(b, round);
            state.action[b].load = q;
            state.action[b].merge = merge + 1;
            block_claim(merge, round);
            state.action[merge].parameter = q;
            for (uint32_t e = 0; e < m->predecessor_count; e++) {
                uint32_t p = f->extra[m->predecessor_first + e],
                         br = br_of(f, p);

                block_claim(p, round);
                state.action[p].pred_load = q;
                state.action[p].pred_arg = f->extra[f->insns[br].c + j];
                state.action[p].pred_count = m->parameter_count;
            }
            any = true;
        }
    }
    return any;
}

/* a load like `load` (its type and flags) of the address v points to, made before
   instruction `at`: its address a pointer, never the integer under an i2p (a round the budget
   ends after keeps it) */
uint32_t load_of(vir::Editor &ed, const vir::Function *f, const vir::Insn &load,
                 uint32_t v, uint32_t at)
{
    vir::Insn y = load;
    uint32_t pointer = pointer_of(f, v);

    if (f->insns[pointer].type == vir::Type::Ptr)
        y.a = pointer;
    else if (f->insns[v].type == vir::Type::Ptr)
        y.a = v;
    else
        y.a = ed.insert(
            vir::Insn{.op = vir::Op::I2p, .type = vir::Type::Ptr, .a = v}, at);
    return ed.insert(y, at);
}

/* block b rebuilt for this round's rewrites */
void block_rebuild(vir::Editor &ed, vir::Function *f, uint32_t b,
                   uint32_t round)
{
    const Action a = state.action[b];
    const vir::Block old = f->blocks[b];
    uint32_t i = old.first, end = old.first + old.insn_count;

    ed.block_restart(b);
    for (; i < old.first + old.parameter_count; i++)
        ed.copy(i);
    if (a.parameter)
        state.made[b] = ed.insert(vir::Insn{.op = vir::Op::Bparam,
                                            .type = f->insns[a.parameter].type},
                                  old.first);
    for (; i < end; i++) {
        const vir::Insn x = f->insns[i];

        if (a.selects && x.op == vir::Op::Load &&
            state.select_round[i] == round + 1) {
            const vir::Insn &select = f->insns[pointer_of(f, x.a)];
            vir::Insn y = select;

            y.type = x.type;
            /* (each arm's load runs whichever the select picks: the original's alias tag
               would be a claim about the bytes the other arm holds, SPEC-vir 7.2) */
            vir::Insn arm = x;

            arm.b = 0;
            y.b = load_of(ed, f, arm, select.b, i);
            y.c = load_of(ed, f, arm, select.c, i);
            ed.replace(i, ed.insert(y, i));
            continue;
        }
        if (i == a.load) {
            ed.replace(i, state.made[a.merge - 1]);
            continue;
        }
        if (a.pred_load && x.op == vir::Op::Br) {
            uint32_t v = load_of(ed, f, f->insns[a.pred_load], a.pred_arg, i);

            for (uint32_t k = 0; k < a.pred_count; k++)
                state.list[k] = f->extra[x.c + k];
            state.list[a.pred_count] = v;
            uint32_t list = vir::extra_add(f, state.list, a.pred_count + 1),
                     br = ed.copy(i);

            if (br)
                f->insns[br].c = list;
            continue;
        }
        ed.copy(i);
    }
}

/* one round's edit: the blocks it claimed, rebuilt (parameters' blocks first: the loads
   replaced read their new parameters) */
bool round_edit(vir::Function *f, uint32_t round)
{
    vir::Editor ed(f);
    uint32_t nb = f->block_count;

    for (uint32_t b = 0; b < nb; b++)
        if (state.action[b].round == round + 1 && state.action[b].parameter)
            block_rebuild(ed, f, b, round);
    for (uint32_t b = 0; b < nb; b++)
        if (state.action[b].round == round + 1 && !state.action[b].parameter)
            block_rebuild(ed, f, b, round);
    return ed.finish();
}

/* a value that only passes a pointer on */
bool passes_on(vir::Op op)
{
    return op == vir::Op::Select || op == vir::Op::I2p || op == vir::Op::P2i ||
           op == vir::Op::Bparam;
}

void mark(uint32_t *n, uint32_t v)
{
    if (!state.live[v]) {
        state.live[v] = 1;
        state.stack[(*n)++] = v;
    }
}

/* the operands of instruction i, live */
void mark_operands(vir::Function *f, uint32_t *n, uint32_t i)
{
    vir::OperandIterator it;
    const uint32_t *p = nullptr;

    vir::operand_iterator_init(&it, f, &f->insns[i], false);
    while ((p = vir::operand_iterator_next(&it)))
        if (*p < f->insn_count)
            mark(n, *p);
}

/*
 * The pointers the rewritten loads no longer read: promotion counts an address in a dead select
 * or block parameter as escaped.  A value other than those that pass a pointer on (and a br,
 * whose arguments are its target's parameters') is live with its operands; what a live one of
 * those is made of is live.
 */
bool sweep(vir::Function *f, uint64_t *changes)
{
    uint32_t n = 0;
    bool any = false;

    if (!vir::cfg_build(f))
        return false;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
            state.block_of[i] = b;
            state.live[i] = 0;
        }
    }
    for (uint32_t v = 0; v < f->constant_count; v++)
        state.live[v] = 1;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            if (!passes_on(f->insns[i].op) && f->insns[i].op != vir::Op::Br)
                mark_operands(f, &n, i);
    }
    auto propagate = [&] {
        while (n) {
            uint32_t x = state.stack[--n], j = 0;

            if (f->insns[x].op != vir::Op::Bparam) {
                if (passes_on(f->insns[x].op))
                    mark_operands(f, &n, x);
                continue;
            }
            if (!parameter_of(f, x, &j))
                continue;
            const vir::Block *m = &f->blocks[state.block_of[x]];

            for (uint32_t e = 0; e < m->predecessor_count; e++) {
                uint32_t br = br_of(f, f->extra[m->predecessor_first + e]);

                if (br)
                    mark(&n, f->extra[f->insns[br].c + j]);
            }
        }
    };
    propagate();
    /* A p2i exposes its slot (SPEC-vir 6.3): a pointer an i2p makes may reach the slot through
       it, and a function stating exposure states it of the p2i too.  Then every p2i stays. */
    bool keep_exposures = (f->flags & vir::VirFunctionFlagExposure) != 0;

    for (uint32_t b = 0; b < f->block_count && !keep_exposures; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            if (f->insns[i].op == vir::Op::I2p && state.live[i])
                keep_exposures = true;
    }
    if (keep_exposures) {
        for (uint32_t b = 0; b < f->block_count; b++) {
            const vir::Block *k = &f->blocks[b];

            for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
                if (f->insns[i].op == vir::Op::P2i)
                    mark(&n, i);
        }
        propagate();
    }
    /* the blocks with a dead value, and those whose br passes to a dead parameter */
    for (uint32_t b = 0; b < f->block_count; b++)
        state.made[b] = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            if (!state.live[i] && passes_on(f->insns[i].op)) {
                state.made[b] = 1;
                any = true;
            }
    }
    if (!any)
        return true;
    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t br = br_of(f, b);

        if (!br || !state.made[f->insns[br].a])
            continue;
        const vir::Block *t = &f->blocks[f->insns[br].a];
        uint32_t kept = 0;

        for (uint32_t j = 0; j < t->parameter_count; j++)
            if (state.live[t->first + j])
                state.list[kept++] = f->extra[f->insns[br].c + j];
        f->insns[br].c = vir::extra_add(f, state.list, kept);
        state.made[b] = 1;
    }
    vir::Editor ed(f);

    for (uint32_t b = 0; b < f->block_count; b++) {
        if (!state.made[b])
            continue;
        uint32_t first = f->blocks[b].first, count = f->blocks[b].insn_count;

        ed.block_restart(b);
        for (uint32_t i = first; i < first + count; i++) {
            if (!state.live[i] && passes_on(f->insns[i].op)) {
                (*changes)++;
                continue;
            }
            ed.copy(i);
        }
    }
    return ed.finish();
}

} // namespace

} // namespace vir::slot_address_loads

namespace vir
{

bool slot_address_loads_run(vir::Function *f, vir::PassContext *ctx)
{
    using vir::slot_address_loads::candidates;
    using vir::slot_address_loads::round_edit;
    using vir::slot_address_loads::round_plan;
    using vir::slot_address_loads::ROUNDS;
    using vir::slot_address_loads::state;
    using vir::slot_address_loads::state_reserve;
    using vir::slot_address_loads::sweep;
    bool changed = false;

    if (!f->slot_count || !candidates(f))
        return false;
    state_reserve();
    /* (one level a round: a tree deeper than the budget keeps its loads, SPEC-vir 10.4) */
    for (uint32_t round = 0; round < ROUNDS && round < ctx->budget; round++) {
        if (!vir::cfg_build(f))
            return changed;
        for (uint32_t b = 0; b < f->block_count; b++)
            state.action[b].round = 0;
        for (uint32_t i = 0; i < f->insn_count; i++)
            state.select_round[i] = 0;
        if (!round_plan(f, round))
            break;
        for (uint32_t b = 0; b < f->block_count; b++)
            if (state.action[b].round == round + 1 && state.action[b].load)
                ctx->changes++;
        for (uint32_t i = 0; i < f->insn_count; i++)
            if (state.select_round[i] == round + 1)
                ctx->changes++;
        changed = true;
        if (!round_edit(f, round))
            return true;
    }
    if (changed && !sweep(f, &ctx->changes))
        return true;
    return changed;
}

} // namespace vir
